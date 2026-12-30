/* FocalUI presents playback operations over Fuji's playback image. */
#include "playback_operation.h"
#include "direct_actions.h"
#include "MenuStack.h"
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "fm_stock_menu_native.h"
#include "menu_rows.h"
#include "session.h"
#include "session_platform.h"
#include "stock_screen.h"
#include "target_facts.generated.h"
#include "ui/dispatch/record_transition_state.h"
#include "ui/record/frame_policy.h"
#include "x70_action_resources.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_menu_driver.h"
#include "x70mod.h"
#include <string.h>

extern unsigned short overlay_current_event_reset_alias(void);
extern int ui_setting_get_current_profile_value_forward(int setting, int index);
extern void ui_setting_set_current_profile_value_forward(int setting, int value, int index);
extern int ui_menu_get_current_entry_value(void);
extern int ui_menu_get_report_field_04(void);
extern int ui_menu_get_cursor_index(void);
extern int ui_u_route_state56_menu_value_to3_or4(void);
extern int ui_machine_56_action_32(void);
extern int ui_machine_65_action_2(void);
extern int ui_state_00a4_event_2_state_0_00ffe8c4(void);
extern int ui_state_00a4_event_e_state_1_00ffeed8(void);
extern int uicom_map_setting_code(int setting, int value, int from_kind, int to_kind);
extern void ui_frame_set_field_f818(int value);
extern void ui_frame_set_field_f8b4(int value);
extern void ui_frame_set_field_f8b8(int value);
extern void ui_frame_set_field_f8cc(int value);
extern int playback_search_begin_selector_step(void);
extern int ui_machine_76_event_dispatch(void);
extern void ui_set_execution(int id, int first, int second, int third, int fourth);
extern int ui_u_complete_state62_request58(void);
extern void ui_u_complete_state62_request58_pending_flag(void);
extern int ui_record_cancel_timer51(void);

enum operation_phase {
    OPERATION_IDLE,
    OPERATION_QUEUED,
    OPERATION_OPENING,
    OPERATION_FRAMING,
    OPERATION_CONFIRMING,
    OPERATION_SAVING,
    OPERATION_SHOWING_SLIDES,
    OPERATION_PRINT_ORDER_EDIT,
    OPERATION_PRINT_ORDER_REVIEW,
    OPERATION_PRINT_ORDER_RESET,
    OPERATION_PRINT_ORDER_REPLACE,
    OPERATION_DATE_SEARCH_PICKER,
    OPERATION_SEARCH_RESULTS,
    OPERATION_DATE_SEARCH_CLOSING,
    OPERATION_FILTER_SEARCH_PREPARING,
    OPERATION_FILTER_SEARCH_APPLYING,
    OPERATION_FILTER_SEARCH_CLOSING,
    OPERATION_FILTER_SEARCH_EMPTY,
    OPERATION_PHOTOBOOK_PREVIEW,
    OPERATION_PHOTOBOOK_CHOOSER,
    OPERATION_PHOTOBOOK_SELECTING,
    OPERATION_PHOTOBOOK_ERASING,
    OPERATION_PHOTOBOOK_CLOSING,
    OPERATION_PHOTOBOOK_FILTER_STOPPING,
};

enum {
    PLAYBACK_NORMAL = 1,
    PLAYBACK_DATE_SELECTOR = 6,
    PLAYBACK_PRINT_ORDER = 0x0e,
    PLAYBACK_ROTATE = 0x0f,
    PLAYBACK_SLIDE_SHOW = 0x10,
    PLAYBACK_CROP = 0x16,
    PLAYBACK_RESIZE = 0x18,
    PLAYBACK_PHOTOBOOK = 0x1b,
    PLAYBACK_OPERATION_ACCEPTED = 2,
    CROP_CONFIRM_SCENE = FOCALIZED_CROP_SCENE + 1,
    RESIZE_SAVE_SCENE = FOCALIZED_RESIZE_SCENE + 1,
    SLIDE_CHANGE_SCENE = FOCALIZED_SLIDE_SHOW_SCENE + 1,
    PRINT_ORDER_EDIT_SCENE = FOCALIZED_PRINT_ORDER_SCENE + 1,
    PRINT_ORDER_REVIEW_SCENE = FOCALIZED_PRINT_ORDER_SCENE + 2,
    PRINT_ORDER_RESET_SCENE = FOCALIZED_PRINT_ORDER_SCENE + 3,
    PRINT_ORDER_REPLACE_SCENE = FOCALIZED_PRINT_ORDER_SCENE + 4,
    PRINT_ORDER_RESET_KEY = 2,
    PLAYBACK_SELECTION_REFRESH_MS = 1000,
    DATE_SEARCH_FILTER = 6,
    DATE_SEARCH_GROUP = 1,
    SEARCH_CREATE = FOCALIZED_IMAGE_SEARCH_CREATE_EXECUTION,
    SEARCH_STOP = SEARCH_CREATE + 1,
    SEARCH_APPLY = SEARCH_CREATE + 2,
    SEARCH_OPEN_PHOTOBOOK = SEARCH_CREATE + 0x10,
    PHOTOBOOK_COUNT = 6,
    PHOTOBOOK_PHOTO_LIMIT = 300,
    PHOTOBOOK_COUNTS_OFFSET = 0x28,
    PHOTOBOOK_PREVIEW_STEP = 1,
    PHOTOBOOK_ERASE_STEP = 5,
    PHOTOBOOK_CHOOSER_STEP = 8,
    PHOTOBOOK_SELECT_ALL_STEP = 13,
    OPERATION_ACTION_TIMEOUT_MS = 8000,
};

X70_SHARED static volatile enum operation_phase phase;
X70_SHARED static volatile enum Focalized_PlaybackOperation operation;
X70_SHARED static volatile int option_key;
X70_SHARED static volatile unsigned int action_deadline;
X70_SHARED static volatile unsigned int pending_key;
static unsigned int print_copies, print_total;
X70_SHARED static volatile unsigned char filter_search_empty;
X70_SHARED static volatile unsigned char filter_search_cancel;
X70_SHARED static volatile unsigned char filter_search_posted;
X70_SHARED static volatile int filter_book_slot;

X70_SHARED static volatile unsigned char search_group, search_predicate;

enum { MAX_SEARCH_CHOICES = 6 };
struct search_category {
    unsigned char group, initial_key;
    signed char predicates[MAX_SEARCH_CHOICES];
};

/* Stock's Image Search category row keys select a group. Within each
 * group Fuji maps the native choice key to a storage search predicate. */
static const struct search_category search_categories[] = {
    [FOCALIZED_SEARCH_BY_UPLOAD_KEY] = {6, 0, {0x27, 0x26, 0x28, 0x29, -1, -1}},
    [FOCALIZED_SEARCH_BY_FACE_KEY] = {2, 0, {3, 0, 1, 2, -1, -1}},
    [FOCALIZED_SEARCH_BY_SCENE_KEY] = {3, 0, {6, 7, 5, 8, 9, 10}},
    [FOCALIZED_SEARCH_BY_TYPE_KEY] = {4, 0, {0x19, 0x1a, -1, -1, 0x1e, -1}},
    [FOCALIZED_SEARCH_BY_FAVORITES_KEY] = {5, 5, {0x20, 0x21, 0x22, 0x23, 0x24, 0x25}},
};

struct search_picker {
    const struct x70_menu_node *table;
    const struct search_category *category;
    unsigned int selected, count;
    int book_slot;
    struct { unsigned int key, resource; } choices[MAX_SEARCH_CHOICES];
};

enum search_panel { SEARCH_PHOTO, SEARCH_ACTIONS, SEARCH_ERASE, SEARCH_PROTECT,
                    SEARCH_SLIDES, SEARCH_CONFIRM };
enum search_action { SEARCH_NO_ACTION, SEARCH_ERASE_FRAME, SEARCH_ERASE_ALL,
                     SEARCH_PROTECT_FRAME, SEARCH_PROTECT_ALL, SEARCH_UNPROTECT_ALL,
                     SEARCH_START_SLIDES };
X70_SHARED static volatile enum search_panel search_panel, search_confirm_from;
X70_SHARED static volatile enum search_action search_action, search_confirm_action;
X70_SHARED static volatile unsigned char search_focus, search_posted, search_exit, search_slides;

enum { DATE_GRID_ROWS = 7 };
struct DateSearchGrid {
    unsigned int page_count, page, count, selected;
    struct { unsigned int kind; char date[20]; } rows[DATE_GRID_ROWS];
};
static struct DateSearchGrid search_dates;

enum photobook_source { PHOTOBOOK_ALL, PHOTOBOOK_DATES, PHOTOBOOK_SAVED, PHOTOBOOK_FILTERED };
enum photobook_panel { PHOTOBOOK_PHOTOS, PHOTOBOOK_ACTIONS, PHOTOBOOK_CONFIRM_ALL, PHOTOBOOK_CONFIRM_ERASE };
enum photobook_command { PHOTOBOOK_NO_COMMAND, PHOTOBOOK_SELECT_ALL, PHOTOBOOK_FINISH,
                        PHOTOBOOK_EDIT, PHOTOBOOK_ERASE, PHOTOBOOK_RETURN_TO_FILTER };
X70_SHARED static volatile enum photobook_panel book_panel;
X70_SHARED static volatile unsigned char book_focus;
X70_SHARED static volatile enum photobook_command book_command;
X70_SHARED static volatile unsigned char book_command_posted;
X70_SHARED static volatile enum photobook_source book_source;
X70_SHARED static volatile unsigned char book_edit_after_close, book_return_to_filter;
static unsigned int book_selected_photos;

/* Machine 56 reads the closed menu's last report when it chooses the
 * slideshow engine and again when canceling during its entry transition. */
static int slide_show_choice(void)
{
    if (phase != OPERATION_IDLE &&
        (operation == FOCALIZED_OPERATION_SLIDE_SHOW || search_slides) &&
        !Focalized_stockMenuOpen()) return option_key;
    return ui_menu_get_current_entry_value();
}

#define SLIDE_SHOW_CHOICE_CALLS(caller) \
    FM_HOOK_CALL(caller, ui_menu_get_current_entry_value, 1, slide_show_choice); \
    FM_HOOK_CALL(caller, ui_menu_get_current_entry_value, 2, slide_show_choice); \
    FM_HOOK_CALL(caller, ui_menu_get_current_entry_value, 3, slide_show_choice); \
    FM_HOOK_CALL(caller, ui_menu_get_current_entry_value, 4, slide_show_choice); \
    FM_HOOK_CALL(caller, ui_menu_get_current_entry_value, 5, slide_show_choice)
SLIDE_SHOW_CHOICE_CALLS(ui_u_route_state56_menu_value_to3_or4);
SLIDE_SHOW_CHOICE_CALLS(ui_machine_56_action_32);
#undef SLIDE_SHOW_CHOICE_CALLS

static int print_order_choice(void)
{
    if (phase != OPERATION_IDLE && operation == FOCALIZED_OPERATION_PRINT_ORDER &&
        record_transition_state.field_006e == PLAYBACK_PRINT_ORDER &&
        !Focalized_stockMenuOpen()) return option_key;
    return ui_menu_get_current_entry_value();
}

FM_HOOK_CALL(ui_state_00a4_event_2_state_0_00ffe8c4, ui_menu_get_current_entry_value, 1, print_order_choice);
FM_HOOK_CALL(ui_state_00a4_event_2_state_0_00ffe8c4, ui_menu_get_current_entry_value, 2, print_order_choice);
FM_HOOK_CALL(ui_state_00a4_event_2_state_0_00ffe8c4, ui_menu_get_current_entry_value, 3, print_order_choice);
FM_HOOK_CALL(ui_state_00a4_event_e_state_1_00ffeed8, ui_menu_get_current_entry_value, 1, print_order_choice);

/* The selector reads the native menu report for the action. The book slot
 * itself lives in the controller because all six FocalUI rows share a page. */
static int opening_photobook(void)
{
    return phase == OPERATION_QUEUED && operation == FOCALIZED_OPERATION_PHOTOBOOK &&
        !Focalized_stockMenuOpen();
}

static int photobook_menu_role(void)
{
    if (!opening_photobook()) return ui_menu_get_report_field_04();
    return book_source == PHOTOBOOK_SAVED ? FOCALIZED_PHOTOBOOK_LIST_ROLE : FOCALIZED_PHOTOBOOK_MAKE_ROLE;
}

static int photobook_menu_index(void)
{
    return opening_photobook() && book_source == PHOTOBOOK_SAVED ? option_key : ui_menu_get_cursor_index();
}

static int photobook_menu_choice(void)
{
    return opening_photobook() ? 0 : ui_menu_get_current_entry_value();
}

FM_HOOK_CALL(playback_search_begin_selector_step, ui_menu_get_report_field_04, 1, photobook_menu_role);
FM_HOOK_CALL(playback_search_begin_selector_step, ui_menu_get_report_field_04, 2, photobook_menu_role);
FM_HOOK_CALL(playback_search_begin_selector_step, ui_menu_get_cursor_index, 1, photobook_menu_index);
FM_HOOK_CALL(playback_search_begin_selector_step, ui_menu_get_current_entry_value, 1, photobook_menu_choice);

static void wait_for_action(void)
{
    action_deadline = FM_FocalHost_timestampMs() + OPERATION_ACTION_TIMEOUT_MS;
    FM_FocalHost_schedule();
}

static void set_phase(enum operation_phase next)
{
    if (phase == next) return;
    phase = next;
    action_deadline = 0;
    pending_key = 0;
    FM_FocalHost_changed();
    FM_FocalHost_schedule();
}

static void finish_operation(void)
{
    const int edit_book = operation == FOCALIZED_OPERATION_PHOTOBOOK && book_edit_after_close;
    const int exit_search = search_exit;
    book_edit_after_close = search_exit = 0;
    set_phase(OPERATION_IDLE);
    if (Focalized_sessionAppOpen()) {
        if (exit_search) Focalized_MenuStack_requestClose();
        else if (edit_book) Focalized_MenuStack_editPhotobook();
        else Focalized_MenuStack_requestBack();
    }
}

static int search_request(int execution)
{
    ui_set_execution(execution, 0, 0, 0, 0);
    return ui_machine_76_event_dispatch();
}

static int search_result_scene(unsigned int scene)
{
    return scene == FOCALIZED_IMAGE_SEARCH_RESULT_SCENE ||
        scene == FOCALIZED_IMAGE_SEARCH_RESULT_SCENE + 1;
}

/* Timer 51 requests stock's search menu when no files match. A queued
 * expiry can survive closing its table and fire through either completion.
 * Only an applied search still showing results can own that expiry. */
static int empty_filter_search(void)
{
    if (operation == FOCALIZED_OPERATION_PHOTOBOOK && book_source == PHOTOBOOK_FILTERED &&
        (phase != OPERATION_IDLE || Focalized_sessionAppOpen())) {
        volatile struct shared_record_transition_state *state = &record_transition_state;
        /* The delayed completion can clear the accepted chooser step
         * before it attempts to reopen the search menu. */
        if ((phase == OPERATION_OPENING || phase == OPERATION_PHOTOBOOK_CHOOSER) &&
            state->field_006e == PLAYBACK_PHOTOBOOK && !state->search_selection_step)
            state->search_selection_step = PHOTOBOOK_CHOOSER_STEP;
        ui_set_execution(0, 0, 0, 0, 0);
        return 0;
    }
    if (operation != FOCALIZED_OPERATION_SEARCH_FILTER ||
        (phase == OPERATION_IDLE && !filter_search_empty))
        return ui_machine_76_event_dispatch();
    if (filter_search_empty || filter_search_cancel ||
        (phase != OPERATION_FILTER_SEARCH_APPLYING && phase != OPERATION_SEARCH_RESULTS) ||
        !search_result_scene(overlay_current_event_reset_alias())) {
        ui_set_execution(0, 0, 0, 0, 0);
        return 0;
    }
    ui_record_cancel_timer51();
    filter_search_empty = 1;
    if (filter_book_slot >= 0) ui_frame_set_field_f8cc(0);
    if (search_request(SEARCH_STOP) == PLAYBACK_OPERATION_ACCEPTED)
        set_phase(OPERATION_FILTER_SEARCH_CLOSING);
    else
        filter_search_cancel = 1;
    return 0;
}

FM_HOOK_CALL(ui_u_complete_state62_request58, ui_machine_76_event_dispatch, 3, empty_filter_search);
FM_HOOK_CALL(ui_u_complete_state62_request58_pending_flag, ui_machine_76_event_dispatch, 3, empty_filter_search);

static void apply_filter_search(void)
{
    filter_search_posted = 0;
    if (phase != OPERATION_FILTER_SEARCH_PREPARING || filter_search_cancel) return;
    ui_frame_set_field_f8b4(search_predicate);
    ui_frame_set_field_f8b8(search_group);
    if (search_request(SEARCH_APPLY) == PLAYBACK_OPERATION_ACCEPTED)
        set_phase(OPERATION_FILTER_SEARCH_APPLYING);
    else
        filter_search_cancel = 1;
}

static void close_filter_search(void)
{
    filter_search_posted = 0;
    ui_record_cancel_timer51();
    if (filter_book_slot >= 0) ui_frame_set_field_f8cc(0);
    if (search_request(SEARCH_STOP) == PLAYBACK_OPERATION_ACCEPTED)
        set_phase(OPERATION_FILTER_SEARCH_CLOSING);
}

static int open_with_choice(volatile struct shared_record_transition_state *state,
                            int setting, unsigned short route, unsigned int address)
{
    int (*open)(void) = (int (*)(void))address;
    const int changes_profile = route != PLAYBACK_PRINT_ORDER || option_key != PRINT_ORDER_RESET_KEY;
    const int previous = changes_profile ? ui_setting_get_current_profile_value_forward(setting, 0) : 0;
    const int value = route == PLAYBACK_SLIDE_SHOW ?
        uicom_map_setting_code(setting, option_key, 0, 1) : option_key;
    if (changes_profile) ui_setting_set_current_profile_value_forward(setting, value, 0);
    state->field_006e = route;
    if (open() == PLAYBACK_OPERATION_ACCEPTED) return 1;
    state->field_006e = PLAYBACK_NORMAL;
    if (changes_profile) ui_setting_set_current_profile_value_forward(setting, previous, 0);
    return 0;
}

static int open_crop(volatile struct shared_record_transition_state *state)
{
    int (*open)(void) = (int (*)(void))FOCALIZED_CROP_OPEN_ADDRESS;
    if (open() != PLAYBACK_OPERATION_ACCEPTED) return 0;
    state->field_006e = PLAYBACK_CROP;
    return 1;
}

static void enable_date_search(int enabled)
{
    ui_frame_set_field_f818(enabled);
    ui_frame_set_field_f8b8(enabled ? DATE_SEARCH_GROUP : 0);
}

static void reset_search_actions(void)
{
    search_panel = SEARCH_PHOTO;
    search_action = SEARCH_NO_ACTION;
    search_focus = search_posted = search_exit = search_slides = 0;
}

static int open_date_search(volatile struct shared_record_transition_state *state)
{
    reset_search_actions();
    int (*open)(void) = (int (*)(void))FOCALIZED_DATE_SEARCH_OPEN_ADDRESS;
    search_dates.count = 0;
    ui_frame_set_field_f8b4(DATE_SEARCH_FILTER);
    enable_date_search(1);
    state->field_006e = PLAYBACK_DATE_SELECTOR;
    if (open() == PLAYBACK_OPERATION_ACCEPTED) return 1;
    state->field_006e = PLAYBACK_NORMAL;
    enable_date_search(0);
    return 0;
}

static volatile unsigned char *photobook_frame_slot(void)
{
    return (volatile unsigned char *)&frame_policy + FOCALIZED_PHOTOBOOK_INDEX_OFFSET;
}

static int open_photobook(volatile struct shared_record_transition_state *state)
{
    volatile unsigned char *slot = photobook_frame_slot();
    const unsigned char previous = *slot;
    *slot = (unsigned char)option_key;
    ui_frame_set_field_f8cc(1);
    if (book_source == PHOTOBOOK_DATES) {
        if (open_date_search(state)) return 1;
    } else {
        state->field_006e = PLAYBACK_PHOTOBOOK;
        if (playback_search_begin_selector_step() == PLAYBACK_OPERATION_ACCEPTED) return 1;
    }
    state->field_006e = PLAYBACK_NORMAL;
    ui_frame_set_field_f8cc(0);
    *slot = previous;
    return 0;
}

static int native_open(volatile struct shared_record_transition_state *state)
{
    switch (operation) {
    case FOCALIZED_OPERATION_RESIZE:
        return open_with_choice(state, FOCALIZED_RESIZE_SETTING, PLAYBACK_RESIZE,
                                FOCALIZED_RESIZE_OPEN_ADDRESS);
    case FOCALIZED_OPERATION_SLIDE_SHOW:
        return open_with_choice(state, FOCALIZED_SLIDE_SHOW_SETTING, PLAYBACK_SLIDE_SHOW,
                                FOCALIZED_SLIDE_SHOW_OPEN_ADDRESS);
    case FOCALIZED_OPERATION_PRINT_ORDER:
        return open_with_choice(state, FOCALIZED_PRINT_ORDER_SETTING, PLAYBACK_PRINT_ORDER,
                                FOCALIZED_PRINT_ORDER_OPEN_ADDRESS);
    case FOCALIZED_OPERATION_CROP:
        return open_crop(state);
    case FOCALIZED_OPERATION_ROTATE: {
        state->field_006e = PLAYBACK_ROTATE;
        const int status = ui_machine_65_action_2();
        /* These returns advance Machine 65 to its rotation controls. */
        if (status == -1 || status == 0x4f) return 1;
        state->field_006e = PLAYBACK_NORMAL;
        return 0;
    }
    case FOCALIZED_OPERATION_DATE_SEARCH:
        return open_date_search(state);
    case FOCALIZED_OPERATION_PHOTOBOOK:
        return open_photobook(state);
    case FOCALIZED_OPERATION_SEARCH_FILTER: {
        reset_search_actions();
        ui_record_cancel_timer51();
        volatile unsigned char *slot = photobook_frame_slot();
        const unsigned char previous = *slot;
        if (filter_book_slot >= 0) {
            *slot = (unsigned char)filter_book_slot;
            ui_frame_set_field_f8cc(1);
        }
        if (search_request(SEARCH_CREATE) == PLAYBACK_OPERATION_ACCEPTED) return 1;
        if (filter_book_slot >= 0) {
            ui_frame_set_field_f8cc(0);
            *slot = previous;
        }
        return 0;
    }
    }
    return 0;
}

static void open_operation(void)
{
    volatile struct shared_record_transition_state *state = &record_transition_state;
    if (!Focalized_sessionAppOpen() || Focalized_sessionStockFocus() != FOCALIZED_INPUT_PLAYBACK ||
        state->field_006e != PLAYBACK_NORMAL || !x70_menu_driver_ready() ||
        !native_open(state)) {
        finish_operation();
        return;
    }
    set_phase(operation == FOCALIZED_OPERATION_SEARCH_FILTER ?
              OPERATION_FILTER_SEARCH_PREPARING : OPERATION_OPENING);
}

static int can_open_operation(void)
{
    return phase == OPERATION_IDLE && !Focalized_sessionNativePlaybackHeld() &&
        Focalized_sessionStockFocus() == FOCALIZED_INPUT_PLAYBACK;
}

static int queue_operation(enum Focalized_PlaybackOperation edit)
{
    operation = edit;
    phase = OPERATION_QUEUED;
    if (x70_menu_post(open_operation)) {
        phase = OPERATION_IDLE;
        return 0;
    }
    FM_FocalHost_schedule();
    return 1;
}

int Focalized_playbackOperationBegin(enum Focalized_PlaybackOperation edit, FM_MenuId row)
{
    if (!can_open_operation()) return 0;
    if (edit != FOCALIZED_OPERATION_CROP && edit != FOCALIZED_OPERATION_ROTATE) {
        int setting = FOCALIZED_RESIZE_SETTING;
        int max_key = 2;
        if (edit == FOCALIZED_OPERATION_SLIDE_SHOW) {
            setting = FOCALIZED_SLIDE_SHOW_SETTING;
            max_key = 4;
        } else if (edit == FOCALIZED_OPERATION_PRINT_ORDER) {
            setting = FOCALIZED_PRINT_ORDER_SETTING;
            max_key = PRINT_ORDER_RESET_KEY;
        }
        const struct x70_menu_node *parent;
        unsigned int raw;
        if (!FM_StockMenu_nativeRow(row, &parent, &raw) ||
            x70_menu_node_setting(parent) != setting || !parent->children_18)
            return 0;
        const int key = parent->children_18[raw].key;
        if (key < 0 || key > max_key) return 0;
        option_key = key;
    }
    return queue_operation(edit);
}

static int photobook_slot(FM_MenuId book)
{
    const struct x70_menu_node *parent;
    unsigned int raw;
    if (!FM_StockMenu_nativeRow(book, &parent, &raw) ||
        parent != menu_tree_roots[FOCALIZED_PHOTOBOOK_LIST_ROLE] || !parent->children_18)
        return -1;
    const int index = parent->children_18[raw].key;
    return index >= 0 && index < PHOTOBOOK_COUNT ? index : -1;
}

static unsigned int photobook_size(unsigned int index)
{
    const volatile unsigned int *book_data = *(const volatile unsigned int *const volatile *)
        FOCALIZED_PHOTOBOOK_COUNTS_POINTER;
    if (!book_data) return 0;
    /* The front-cover reference precedes the selected JPEGs. */
    const unsigned int entries = book_data[PHOTOBOOK_COUNTS_OFFSET / sizeof(*book_data) + index];
    return entries > 0 && entries <= PHOTOBOOK_PHOTO_LIMIT + 1 ? entries - 1 : 0;
}

static void prepare_photobook(int index, enum photobook_source source)
{
    option_key = index;
    book_panel = PHOTOBOOK_PHOTOS;
    book_focus = 0;
    book_command = PHOTOBOOK_NO_COMMAND;
    book_command_posted = 0;
    book_source = source;
    book_edit_after_close = book_return_to_filter = 0;
    book_selected_photos = photobook_size(index);
}

static int begin_photobook(int index, enum photobook_source source)
{
    if (index < 0 || !can_open_operation()) return 0;
    prepare_photobook(index, source);
    return queue_operation(FOCALIZED_OPERATION_PHOTOBOOK);
}

int Focalized_photobookBegin(FM_MenuId book)
{
    return begin_photobook(photobook_slot(book), PHOTOBOOK_ALL);
}

int Focalized_photobookPreviewBegin(FM_MenuId book)
{
    const int index = photobook_slot(book);
    if (index < 0 || !photobook_size(index)) return 0;
    return begin_photobook(index, PHOTOBOOK_SAVED) ? 1 : -1;
}

int Focalized_photobookSearchContext(FM_MenuId list)
{
    const struct x70_menu_node *parent;
    unsigned int raw;
    /* The search table is shared by Image Search and Photobook. */
    return FM_StockMenu_nativeRow(list, &parent, &raw) &&
        parent == menu_tree_roots[FOCALIZED_PHOTOBOOK_MAKE_ROLE] && parent->children_18 &&
        parent->children_18[raw].key == FOCALIZED_PHOTOBOOK_BY_SEARCH_KEY;
}

int Focalized_dateSearchBegin(FM_MenuId list, FM_MenuId owner)
{
    if (Focalized_photobookSearchContext(list))
        return begin_photobook(photobook_slot(owner), PHOTOBOOK_DATES);
    return can_open_operation() && queue_operation(FOCALIZED_OPERATION_DATE_SEARCH);
}

int Focalized_playbackOperationActive(void)
{
    return phase != OPERATION_IDLE;
}

static enum operation_phase playback_scene(void)
{
    const unsigned int scene = overlay_current_event_reset_alias();
    if (search_slides && (scene == FOCALIZED_SLIDE_SHOW_SCENE || scene == SLIDE_CHANGE_SCENE))
        return OPERATION_SHOWING_SLIDES;
    const int date_picker = scene == FOCALIZED_DATE_SEARCH_PICKER_SCENE ||
        scene == FOCALIZED_DATE_SEARCH_PICKER_SCENE + 1;
    switch (operation) {
    case FOCALIZED_OPERATION_ROTATE:
        if (scene == FOCALIZED_ROTATE_SCENE || scene == FOCALIZED_ROTATE_SCENE + 1)
            return OPERATION_FRAMING;
        break;
    case FOCALIZED_OPERATION_CROP:
        if (scene == FOCALIZED_CROP_SCENE) return OPERATION_FRAMING;
        if (scene == CROP_CONFIRM_SCENE) return OPERATION_CONFIRMING;
        break;
    case FOCALIZED_OPERATION_RESIZE:
        if (scene == FOCALIZED_RESIZE_SCENE) return OPERATION_CONFIRMING;
        if (scene == RESIZE_SAVE_SCENE) return OPERATION_SAVING;
        break;
    case FOCALIZED_OPERATION_SLIDE_SHOW:
        if (scene == FOCALIZED_SLIDE_SHOW_SCENE || scene == SLIDE_CHANGE_SCENE)
            return OPERATION_SHOWING_SLIDES;
        break;
    case FOCALIZED_OPERATION_PRINT_ORDER:
        if (scene == FOCALIZED_PRINT_ORDER_SCENE || scene == PRINT_ORDER_EDIT_SCENE)
            return OPERATION_PRINT_ORDER_EDIT;
        if (scene == PRINT_ORDER_REVIEW_SCENE) return OPERATION_PRINT_ORDER_REVIEW;
        if (scene == PRINT_ORDER_RESET_SCENE) return OPERATION_PRINT_ORDER_RESET;
        if (scene == PRINT_ORDER_REPLACE_SCENE) return OPERATION_PRINT_ORDER_REPLACE;
        break;
    case FOCALIZED_OPERATION_DATE_SEARCH:
        if (phase == OPERATION_DATE_SEARCH_CLOSING) break;
        if (date_picker) return OPERATION_DATE_SEARCH_PICKER;
        /* fall through */
    case FOCALIZED_OPERATION_SEARCH_FILTER:
        if (search_result_scene(scene)) return OPERATION_SEARCH_RESULTS;
        break;
    case FOCALIZED_OPERATION_PHOTOBOOK:
        if (phase == OPERATION_DATE_SEARCH_CLOSING || phase == OPERATION_PHOTOBOOK_CLOSING ||
            phase == OPERATION_PHOTOBOOK_ERASING || phase == OPERATION_PHOTOBOOK_FILTER_STOPPING) break;
        if (book_source == PHOTOBOOK_DATES && date_picker) return OPERATION_DATE_SEARCH_PICKER;
        if (book_source == PHOTOBOOK_SAVED && scene == FOCALIZED_PHOTOBOOK_CHOOSER_SCENE - 1)
            return OPERATION_PHOTOBOOK_PREVIEW;
        if (phase == OPERATION_PHOTOBOOK_SELECTING &&
            (record_transition_state.search_selection_step != PHOTOBOOK_CHOOSER_STEP ||
             !x70_menu_driver_ready()))
            break;
        if (scene == FOCALIZED_PHOTOBOOK_CHOOSER_SCENE ||
            scene == FOCALIZED_PHOTOBOOK_CHOOSER_SCENE + 1)
            return OPERATION_PHOTOBOOK_CHOOSER;
        break;
    }
    return OPERATION_IDLE;
}

static int operation_takes_input(void)
{
    const enum operation_phase current = phase;
    return (current == OPERATION_FRAMING || current == OPERATION_CONFIRMING ||
            current == OPERATION_SHOWING_SLIDES || current == OPERATION_PRINT_ORDER_EDIT ||
            current == OPERATION_PRINT_ORDER_REVIEW || current == OPERATION_PRINT_ORDER_RESET ||
            current == OPERATION_PRINT_ORDER_REPLACE || current == OPERATION_DATE_SEARCH_PICKER ||
            current == OPERATION_SEARCH_RESULTS || current == OPERATION_PHOTOBOOK_CHOOSER ||
            current == OPERATION_PHOTOBOOK_PREVIEW) &&
        playback_scene() == current;
}

static void photobook_panel(enum photobook_panel next)
{
    book_panel = next;
    book_focus = 0;
    FM_FocalHost_changed();
    FM_FocalHost_schedule();
}

static void request_photobook(enum photobook_command command)
{
    if (!operation_takes_input() || book_command) return;
    book_command = command;
    photobook_panel(PHOTOBOOK_PHOTOS);
    wait_for_action();
}

static int search_ready(void)
{
    const volatile unsigned int *pending = (const volatile unsigned int *)
        ((const volatile unsigned char *)&frame_policy + FOCALIZED_PHOTOBOOK_PENDING_OFFSET);
    return x70_menu_driver_ready() && !(pending[0] | pending[1]);
}

static int search_results_active(void)
{
    return phase == OPERATION_SEARCH_RESULTS &&
        (operation == FOCALIZED_OPERATION_DATE_SEARCH || operation == FOCALIZED_OPERATION_SEARCH_FILTER);
}

static int search_scope_ready(void)
{
    const volatile unsigned char *policy = (const volatile unsigned char *)&frame_policy;
    const volatile unsigned int *filter =
        (const volatile unsigned int *)(policy + FOCALIZED_IMAGE_SEARCH_ACTIVE_OFFSET);
    if (!search_results_active() || !search_result_scene(overlay_current_event_reset_alias()) ||
        Focalized_stockMenuOpen() || !search_ready()) return 0;
    if (operation == FOCALIZED_OPERATION_DATE_SEARCH)
        return filter[6] == DATE_SEARCH_GROUP &&
            *(const volatile unsigned int *)(policy + FOCALIZED_DATE_SEARCH_ACTIVE_OFFSET) == 1;
    return filter_book_slot < 0 && filter[0] == 1 &&
        filter[5] == search_predicate && filter[6] == search_group;
}

static void show_search_panel(enum search_panel panel)
{
    search_panel = panel;
    search_focus = 0;
    FM_FocalHost_changed();
}

static void run_search_action(void)
{
    int status = FOCALIZED_DIRECT_REFUSED;
    if (search_action && Focalized_sessionAppOpen() && search_scope_ready()) {
        switch (search_action) {
        case SEARCH_ERASE_FRAME:
            status = Focalized_DirectFrame(FOCALIZED_DIRECT_FRAME_ERASE);
            break;
        case SEARCH_ERASE_ALL:
            status = Focalized_directConfirm(FOCALIZED_DIRECT_ERASE_ALL);
            break;
        case SEARCH_PROTECT_FRAME:
            status = Focalized_DirectFrame(FOCALIZED_DIRECT_FRAME_PROTECT);
            break;
        case SEARCH_PROTECT_ALL:
            status = Focalized_directConfirm(FOCALIZED_DIRECT_PROTECT_ALL);
            break;
        case SEARCH_UNPROTECT_ALL:
            status = Focalized_directConfirm(FOCALIZED_DIRECT_UNPROTECT_ALL);
            break;
        case SEARCH_START_SLIDES:
            search_slides = 1;
            if (open_with_choice(&record_transition_state, FOCALIZED_SLIDE_SHOW_SETTING,
                                 PLAYBACK_SLIDE_SHOW, FOCALIZED_SLIDE_SHOW_OPEN_ADDRESS)) {
                set_phase(OPERATION_OPENING);
                status = FOCALIZED_DIRECT_DONE;
            } else {
                search_slides = 0;
            }
            break;
        case SEARCH_NO_ACTION:
            break;
        }
    }
    if (status != FOCALIZED_DIRECT_REFUSED) {
        search_action = SEARCH_NO_ACTION;
        action_deadline = 0;
        show_search_panel(SEARCH_PHOTO);
    }
    search_posted = 0;
}

static void search_action_tick(void)
{
    if (!search_action) return;
    if ((int)(FM_FocalHost_timestampMs() - action_deadline) >= 0 || !Focalized_sessionAppOpen()) {
        search_action = SEARCH_NO_ACTION;
        action_deadline = 0;
        FM_FocalHost_changed();
        return;
    }
    if (!search_posted && search_scope_ready()) {
        search_posted = 1;
        if (x70_menu_post(run_search_action)) search_posted = 0;
    }
    FM_FocalHost_wait(1);
    FM_FocalHost_schedule();
}

static void erase_photobook(void)
{
    volatile struct shared_record_transition_state *state = &record_transition_state;
    void (*erase)(void) = (void (*)(void))FOCALIZED_PHOTOBOOK_ERASE_REQUEST;
    /* Erase completion otherwise opens the stock book list. The request
     * still uses the selected slot when the menu-reopen flag is clear. */
    ui_frame_set_field_f8cc(0);
    state->search_selection_step = PHOTOBOOK_ERASE_STEP;
    erase();
    if (ui_machine_76_event_dispatch() == PLAYBACK_OPERATION_ACCEPTED) {
        set_phase(OPERATION_PHOTOBOOK_ERASING);
    } else {
        state->search_selection_step = PHOTOBOOK_PREVIEW_STEP;
        ui_frame_set_field_f8cc(1);
    }
}

static int erased_book_ready(void)
{
    const volatile struct shared_record_transition_state *state = &record_transition_state;
    return state->search_selection_step == 0 && search_ready();
}

static void finish_erased_book(void)
{
    if (phase == OPERATION_PHOTOBOOK_ERASING && erased_book_ready()) {
        volatile struct shared_record_transition_state *state = &record_transition_state;
        int (*finish)(void) = (int (*)(void))FOCALIZED_PHOTOBOOK_PREVIEW_END;
        /* Delete settles at step zero with the display blanked. Run the
         * preview teardown from step one to restore ordinary Playback. */
        state->search_selection_step = PHOTOBOOK_PREVIEW_STEP;
        if (finish() == PLAYBACK_OPERATION_ACCEPTED) set_phase(OPERATION_PHOTOBOOK_CLOSING);
        else state->search_selection_step = 0;
    }
    book_command_posted = 0;
}

static void run_photobook_command(void)
{
    const enum photobook_command command = book_command;
    if (command && operation == FOCALIZED_OPERATION_PHOTOBOOK &&
        operation_takes_input() && search_ready()) {
        if (command == PHOTOBOOK_FINISH || command == PHOTOBOOK_EDIT ||
            command == PHOTOBOOK_RETURN_TO_FILTER) {
            const unsigned int address = phase == OPERATION_PHOTOBOOK_PREVIEW ?
                FOCALIZED_PHOTOBOOK_PREVIEW_END : FOCALIZED_PHOTOBOOK_FINISH_ADDRESS;
            int (*finish)(void) = (int (*)(void))address;
            if (finish() == PLAYBACK_OPERATION_ACCEPTED) {
                book_edit_after_close = command == PHOTOBOOK_EDIT;
                book_return_to_filter = command == PHOTOBOOK_RETURN_TO_FILTER;
                set_phase(OPERATION_PHOTOBOOK_CLOSING);
            }
        } else if (command == PHOTOBOOK_ERASE) {
            erase_photobook();
        } else {
            volatile struct shared_record_transition_state *state = &record_transition_state;
            const unsigned short old_step = state->search_selection_step;
            void (*request)(void) = (void (*)(void))FOCALIZED_PHOTOBOOK_SELECT_ALL_REQUEST;
            /* Step 13 receives the bulk selection result and restarts the
             * photo chooser. Submit the request after the FocalUI prompt. */
            state->search_selection_step = PHOTOBOOK_SELECT_ALL_STEP;
            request();
            if (ui_machine_76_event_dispatch() == PLAYBACK_OPERATION_ACCEPTED)
                set_phase(OPERATION_PHOTOBOOK_SELECTING);
            else
                state->search_selection_step = old_step;
        }
        book_command = PHOTOBOOK_NO_COMMAND;
        wait_for_action();
    }
    book_command_posted = 0;
}

static void photobook_tick(void)
{
    if (book_command_posted) return;
    if (phase == OPERATION_PHOTOBOOK_ERASING) {
        if (!erased_book_ready()) return;
        book_command_posted = 1;
        if (x70_menu_post(finish_erased_book)) book_command_posted = 0;
        return;
    }
    if (!book_command) return;
    if ((int)(FM_FocalHost_timestampMs() - action_deadline) >= 0) {
        book_command = PHOTOBOOK_NO_COMMAND;
        return;
    }
    if (!operation_takes_input() || !search_ready() || x70_menu_driver_busy()) return;
    book_command_posted = 1;
    if (x70_menu_post(run_photobook_command)) book_command_posted = 0;
}

static void photobook_activate(void)
{
    switch (book_panel) {
    case PHOTOBOOK_PHOTOS: photobook_panel(PHOTOBOOK_ACTIONS); break;
    case PHOTOBOOK_ACTIONS:
        if (book_source == PHOTOBOOK_SAVED) {
            if (book_focus) photobook_panel(PHOTOBOOK_CONFIRM_ERASE);
            else request_photobook(PHOTOBOOK_EDIT);
        } else if (book_focus) {
            request_photobook(PHOTOBOOK_FINISH);
        } else {
            photobook_panel(PHOTOBOOK_CONFIRM_ALL);
        }
        break;
    case PHOTOBOOK_CONFIRM_ALL:
        if (book_focus) request_photobook(PHOTOBOOK_SELECT_ALL);
        else photobook_panel(PHOTOBOOK_ACTIONS);
        break;
    case PHOTOBOOK_CONFIRM_ERASE:
        if (book_focus) request_photobook(PHOTOBOOK_ERASE);
        else photobook_panel(PHOTOBOOK_ACTIONS);
        break;
    }
}

static void request_operation_key(enum x70_menu_driver_key key)
{
    if (!operation_takes_input() || pending_key || x70_menu_driver_busy()) return;
    pending_key = (unsigned int)key + 1;
    wait_for_action();
}

static void photobook_back(void)
{
    if (book_panel != PHOTOBOOK_PHOTOS) {
        photobook_panel(book_panel == PHOTOBOOK_ACTIONS ? PHOTOBOOK_PHOTOS : PHOTOBOOK_ACTIONS);
    } else if (book_source == PHOTOBOOK_DATES) {
        /* Fuji returns to the date picker, retaining the book and its
         * on-card selection. A second Back closes the picker. */
        request_operation_key(X70_MENU_DRIVER_BACK);
    } else {
        request_photobook(book_source == PHOTOBOOK_FILTERED ? PHOTOBOOK_RETURN_TO_FILTER :
                            PHOTOBOOK_FINISH);
    }
}

static void send_operation_key(void)
{
    /* OK on ordinary Playback would open its menu. Leave no driver key held
     * across a change of scene or a transition that already owns input. */
    if (!pending_key) return;
    if ((int)(FM_FocalHost_timestampMs() - action_deadline) >= 0) {
        pending_key = 0;
        return;
    }
    if (!operation_takes_input() || !x70_menu_driver_ready() || x70_menu_driver_busy()) return;
    const enum x70_menu_driver_key key = (enum x70_menu_driver_key)(pending_key - 1);
    pending_key = 0;
    const int close_date_selector = key == X70_MENU_DRIVER_BACK && phase == OPERATION_DATE_SEARCH_PICKER;
    /* Date search normally reopens the native search menu here. With its
     * search flags cleared, the same Back action returns to Playback. */
    const int close_book_dates = close_date_selector && operation == FOCALIZED_OPERATION_PHOTOBOOK;
    if (close_date_selector) {
        enable_date_search(0);
        if (close_book_dates) ui_frame_set_field_f8cc(0);
    }
    if (x70_menu_driver_press(key, 0) == X70_MENU_DRIVER_WAITING) {
        if (close_date_selector) set_phase(OPERATION_DATE_SEARCH_CLOSING);
        wait_for_action();
    } else if (close_date_selector) {
        enable_date_search(1);
        if (close_book_dates) ui_frame_set_field_f8cc(1);
    }
}

int Focalized_playbackOperationBack(void)
{
    if (!Focalized_playbackOperationActive()) return 0;
    if (search_slides) {
        request_operation_key(X70_MENU_DRIVER_CONFIRM);
        return 1;
    }
    if (operation == FOCALIZED_OPERATION_SEARCH_FILTER) {
        if (phase == OPERATION_FILTER_SEARCH_EMPTY) set_phase(OPERATION_IDLE);
        else {
            filter_search_cancel = 1;
            FM_FocalHost_schedule();
        }
        return 1;
    }
    if (operation == FOCALIZED_OPERATION_PHOTOBOOK && phase != OPERATION_DATE_SEARCH_PICKER) {
        photobook_back();
        return 1;
    }
    /* Slide Show and the committed Print Order review close on OK. */
    request_operation_key(phase == OPERATION_SHOWING_SLIDES || phase == OPERATION_PRINT_ORDER_REVIEW ?
                          X70_MENU_DRIVER_CONFIRM : X70_MENU_DRIVER_BACK);
    return 1;
}

int Focalized_playbackOperationUsesNativeKey(const struct Focal_Event *event)
{
    if (!operation_takes_input()) return 0;
    if ((phase == OPERATION_SHOWING_SLIDES || phase == OPERATION_PRINT_ORDER_REVIEW ||
         phase == OPERATION_DATE_SEARCH_PICKER) &&
        event->kind == FOCAL_BACK) return 0;
    if (event->kind == FOCAL_ACTIVATE || event->kind == FOCAL_BACK) {
        wait_for_action();
        return 1;
    }
    if (event->kind != FOCAL_MOVE && event->kind != FOCAL_ADJUST) return 0;
    if (phase == OPERATION_PRINT_ORDER_EDIT || phase == OPERATION_DATE_SEARCH_PICKER ||
        phase == OPERATION_PHOTOBOOK_CHOOSER) {
        action_deadline = FM_FocalHost_timestampMs() + PLAYBACK_SELECTION_REFRESH_MS;
        FM_FocalHost_schedule();
    }
    return 1;
}

static void search_results_back(void)
{
    switch (search_panel) {
    case SEARCH_PHOTO: (void)Focalized_playbackOperationBack(); break;
    case SEARCH_ACTIONS: show_search_panel(SEARCH_PHOTO); break;
    case SEARCH_CONFIRM: show_search_panel(search_confirm_from); break;
    default: show_search_panel(SEARCH_ACTIONS); break;
    }
}

static void search_results_activate(void)
{
    if (!operation_takes_input() || search_action) return;
    if (search_panel == SEARCH_PHOTO) {
        if (search_scope_ready()) show_search_panel(SEARCH_ACTIONS);
    } else if (search_panel == SEARCH_ACTIONS) {
        if (search_focus == 3) {
            search_exit = 1;
            show_search_panel(SEARCH_PHOTO);
            (void)Focalized_playbackOperationBack();
        } else {
            show_search_panel(SEARCH_ERASE + search_focus);
        }
    } else if (search_panel == SEARCH_CONFIRM) {
        if (!search_focus) {
            show_search_panel(search_confirm_from);
        } else {
            search_action = search_confirm_action;
            wait_for_action();
        }
    } else if (search_panel == SEARCH_SLIDES) {
        option_key = search_focus;
        search_action = SEARCH_START_SLIDES;
        wait_for_action();
    } else {
        search_confirm_from = search_panel;
        search_confirm_action = (search_panel == SEARCH_ERASE ? SEARCH_ERASE_FRAME :
                                 SEARCH_PROTECT_FRAME) + search_focus;
        show_search_panel(SEARCH_CONFIRM);
    }
}

static int search_results_input(const struct Focal_Event *event)
{
    if (search_action) return 1;
    if (event->kind == FOCAL_ACTIVATE) {
        search_results_activate();
        return 1;
    }
    if (search_panel == SEARCH_PHOTO) return 0;
    if (event->kind == FOCAL_BACK) {
        search_results_back();
        return 1;
    }
    if (event->kind == FOCAL_MOVE || event->kind == FOCAL_ADJUST) {
        static const unsigned char row_count[] = {0, 4, 2, 3, 5, 2};
        const unsigned int count = row_count[search_panel];
        if (event->kind == FOCAL_ADJUST || event->direction == FOCAL_UP || event->direction == FOCAL_DOWN) {
            const int up = event->kind == FOCAL_ADJUST ? event->amount < 0 : event->direction == FOCAL_UP;
            search_focus = (search_focus + (up ? count - 1 : 1)) % count;
            FM_FocalHost_changed();
        }
        return 1;
    }
    return 0;
}

static void rotate_button(void *context, unsigned int index)
{
    (void)context;
    static const enum x70_menu_driver_key keys[] = {
        X70_MENU_DRIVER_CONFIRM, X70_MENU_DRIVER_BACK, X70_MENU_DRIVER_UP, X70_MENU_DRIVER_DOWN,
    };
    if (index < sizeof keys / sizeof *keys) request_operation_key(keys[index]);
}

int Focalized_playbackOperationConsumesKey(const struct Focal_Event *event)
{
    if (operation == FOCALIZED_OPERATION_ROTATE && phase != OPERATION_IDLE) {
        if (event->kind == FOCAL_ACTIVATE) rotate_button(0, 0);
        else if (event->kind == FOCAL_BACK) rotate_button(0, 1);
        else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_UP) rotate_button(0, 2);
        else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_DOWN) rotate_button(0, 3);
        else return 0;
        return 1;
    }
    if (search_slides && (event->kind == FOCAL_ACTIVATE || event->kind == FOCAL_BACK)) {
        request_operation_key(X70_MENU_DRIVER_CONFIRM);
        return 1;
    }
    if (search_results_active() && search_results_input(event)) return 1;
    if (operation == FOCALIZED_OPERATION_SEARCH_FILTER && phase != OPERATION_IDLE) {
        if (event->kind == FOCAL_BACK) return Focalized_playbackOperationBack();
        if (event->kind == FOCAL_ACTIVATE) return 1;
    }
    if (operation == FOCALIZED_OPERATION_PHOTOBOOK && phase == OPERATION_DATE_SEARCH_PICKER)
        return !operation_takes_input() && event->kind == FOCAL_ACTIVATE;
    if (operation == FOCALIZED_OPERATION_PHOTOBOOK && phase != OPERATION_IDLE) {
        const int chooser = operation_takes_input() && !book_command && !x70_menu_driver_busy();
        if (event->kind == FOCAL_ACTIVATE || event->kind == FOCAL_BACK) {
            if (chooser) {
                if (event->kind == FOCAL_ACTIVATE) photobook_activate();
                else photobook_back();
            }
            return 1;
        }
        if (book_panel != PHOTOBOOK_PHOTOS &&
            (event->kind == FOCAL_MOVE || event->kind == FOCAL_ADJUST)) {
            if (chooser) {
                const int last = event->kind == FOCAL_ADJUST ? event->amount > 0 :
                    event->direction == FOCAL_DOWN || event->direction == FOCAL_RIGHT;
                book_focus = (unsigned char)last;
                FM_FocalHost_changed();
                FM_FocalHost_schedule();
            }
            return 1;
        }
    }
    /* The stock filtered-results OK would open its actions menu. Return to
     * the FocalUI date selector directly from a physical Back or its footer. */
    return operation == FOCALIZED_OPERATION_DATE_SEARCH && phase != OPERATION_IDLE &&
        phase != OPERATION_DATE_SEARCH_PICKER && event->kind == FOCAL_ACTIVATE;
}

static void refresh_print_order(void)
{
    const volatile unsigned char *policy = (const volatile unsigned char *)&frame_policy;
    const unsigned int copies = *(const volatile unsigned short *)
        (policy + FOCALIZED_PRINT_ORDER_COPIES_OFFSET);
    const unsigned int total = *(const volatile unsigned int *)FOCALIZED_PRINT_ORDER_TOTAL_ADDRESS;
    if (copies == print_copies && total == print_total) return;
    print_copies = copies;
    print_total = total;
    FM_FocalHost_changed();
}

static void refresh_search_dates(void)
{
    const volatile unsigned char *grid = *(const volatile unsigned char *const volatile *)
        FOCALIZED_DATE_SEARCH_GRID_POINTER;
    if (!grid) return;
    const struct DateSearchGrid visible =
        *(const volatile struct DateSearchGrid *)(grid + FOCALIZED_DATE_SEARCH_GRID_OFFSET);
    if (visible.count > DATE_GRID_ROWS || (visible.count && visible.selected >= visible.count) ||
        !memcmp(&search_dates, &visible, sizeof(visible))) return;
    search_dates = visible;
    FM_FocalHost_changed();
}

static void refresh_photobook_count(void)
{
    const unsigned int selected = photobook_size(option_key);
    if (selected == book_selected_photos) return;
    book_selected_photos = selected;
    FM_FocalHost_changed();
}

static int filtered_book_ready(void)
{
    return record_transition_state.search_step == 0 &&
        overlay_current_event_reset_alias() == FOCALIZED_PHOTOBOOK_FILTER_READY_SCENE;
}

static void open_filtered_photobook(void)
{
    filter_search_posted = 0;
    if (phase != OPERATION_FILTER_SEARCH_APPLYING || filter_search_cancel ||
        filter_search_empty || !filtered_book_ready()) return;

    volatile struct shared_record_transition_state *state = &record_transition_state;
    const unsigned short previous_step = state->search_selection_step;
    ui_record_cancel_timer51();
    state->field_006e = PLAYBACK_PHOTOBOOK;
    state->search_selection_step = PHOTOBOOK_CHOOSER_STEP;
    if (search_request(SEARCH_OPEN_PHOTOBOOK) == PLAYBACK_OPERATION_ACCEPTED) {
        prepare_photobook(filter_book_slot, PHOTOBOOK_FILTERED);
        operation = FOCALIZED_OPERATION_PHOTOBOOK;
        set_phase(OPERATION_OPENING);
    } else {
        state->search_selection_step = previous_step;
        state->field_006e = PLAYBACK_NORMAL;
        filter_search_cancel = 1;
    }
}

static void stop_photobook_filter(void)
{
    book_command_posted = 0;
    ui_record_cancel_timer51();
    ui_frame_set_field_f8cc(0);
    if (search_request(SEARCH_STOP) == PLAYBACK_OPERATION_ACCEPTED)
        set_phase(OPERATION_PHOTOBOOK_FILTER_STOPPING);
}

static void filter_search_tick(void)
{
    const int app_open = Focalized_sessionAppOpen();
    /* A visible result waits for input or for Fuji's no-matches timer.
     * Continuous UI work here starves the X70 input task's idle boundary. */
    if (app_open && phase == OPERATION_SEARCH_RESULTS && !filter_search_cancel) return;
    const int settled = search_ready();
    if (phase == OPERATION_FILTER_SEARCH_CLOSING && settled &&
        Focalized_sessionStockFocus() == FOCALIZED_INPUT_PLAYBACK &&
        playback_scene() != OPERATION_SEARCH_RESULTS) {
        if (search_exit) finish_operation();
        else set_phase(filter_search_empty && !filter_search_cancel && app_open ?
                       OPERATION_FILTER_SEARCH_EMPTY : OPERATION_IDLE);
        return;
    }
    if (!app_open) (void)Focalized_playbackOperationBack();
    if (phase == OPERATION_FILTER_SEARCH_EMPTY) return;
    if (settled && !filter_search_posted && phase != OPERATION_FILTER_SEARCH_CLOSING) {
        void (*callback)(void) = 0;
        if (filter_search_cancel) callback = close_filter_search;
        else if (phase == OPERATION_FILTER_SEARCH_PREPARING) callback = apply_filter_search;
        else if (phase == OPERATION_FILTER_SEARCH_APPLYING) {
            if (filter_book_slot >= 0 && filtered_book_ready()) callback = open_filtered_photobook;
            else if (filter_book_slot < 0 && playback_scene() == OPERATION_SEARCH_RESULTS)
                set_phase(OPERATION_SEARCH_RESULTS);
        }
        if (callback) {
            filter_search_posted = 1;
            if (x70_menu_post(callback)) filter_search_posted = 0;
        }
    }
    FM_FocalHost_wait(1);
    FM_FocalHost_schedule();
}

void Focalized_playbackOperationTick(void)
{
    if (phase == OPERATION_IDLE || phase == OPERATION_QUEUED) return;
    search_action_tick();
    if (search_slides) {
        const enum operation_phase scene = playback_scene();
        if (scene == OPERATION_SHOWING_SLIDES) set_phase(scene);
        else if (scene == OPERATION_SEARCH_RESULTS && phase == OPERATION_SHOWING_SLIDES) {
            search_slides = 0;
            set_phase(scene);
            return;
        } else if (Focalized_sessionStockFocus() == FOCALIZED_INPUT_PLAYBACK &&
                   record_transition_state.field_006e == PLAYBACK_NORMAL) {
            search_slides = 0;
            if (operation == FOCALIZED_OPERATION_SEARCH_FILTER) {
                filter_search_cancel = 1;
                set_phase(OPERATION_SEARCH_RESULTS);
            } else {
                enable_date_search(0);
                finish_operation();
            }
            return;
        }
        if (!Focalized_sessionAppOpen()) (void)Focalized_playbackOperationBack();
        send_operation_key();
        if (phase == OPERATION_OPENING || pending_key || action_deadline) {
            FM_FocalHost_wait(1);
            FM_FocalHost_schedule();
        }
        return;
    }
    if (operation == FOCALIZED_OPERATION_SEARCH_FILTER) {
        filter_search_tick();
        return;
    }
    const enum operation_phase current = playback_scene();
    if (current != OPERATION_IDLE) set_phase(current);
    else if ((operation != FOCALIZED_OPERATION_DATE_SEARCH || phase == OPERATION_DATE_SEARCH_CLOSING) &&
             Focalized_sessionStockFocus() == FOCALIZED_INPUT_PLAYBACK &&
             ((const volatile struct shared_record_transition_state *)&record_transition_state)
                 ->field_006e == PLAYBACK_NORMAL) {
        if (operation == FOCALIZED_OPERATION_PHOTOBOOK) {
            if (book_source == PHOTOBOOK_FILTERED) {
                if (search_ready()) {
                    if (phase == OPERATION_PHOTOBOOK_FILTER_STOPPING) {
                        if (book_return_to_filter) set_phase(OPERATION_IDLE);
                        else finish_operation();
                        return;
                    }
                    if (!book_command_posted) {
                        book_command_posted = 1;
                        if (x70_menu_post(stop_photobook_filter)) book_command_posted = 0;
                    }
                }
                FM_FocalHost_wait(1);
                FM_FocalHost_schedule();
                return;
            }
            if (book_source == PHOTOBOOK_DATES) enable_date_search(0);
            if (book_source != PHOTOBOOK_ALL) ui_frame_set_field_f8cc(0);
        }
        finish_operation();
        return;
    }
    if (current == OPERATION_PRINT_ORDER_EDIT || current == OPERATION_PRINT_ORDER_REVIEW)
        refresh_print_order();
    if (current == OPERATION_DATE_SEARCH_PICKER) {
        refresh_search_dates();
        if (search_exit) request_operation_key(X70_MENU_DRIVER_BACK);
    }
    if (current == OPERATION_PHOTOBOOK_CHOOSER) refresh_photobook_count();
    /* A renderer failure or a mode change can retire the menu first.
     * Back from confirmation reaches the editor, then Back leaves it. */
    if (!Focalized_sessionAppOpen()) (void)Focalized_playbackOperationBack();
    if (operation == FOCALIZED_OPERATION_PHOTOBOOK) photobook_tick();
    send_operation_key();
    const unsigned int deadline = action_deadline;
    if (phase == OPERATION_OPENING || phase == OPERATION_SAVING || !Focalized_sessionAppOpen() ||
        phase == OPERATION_DATE_SEARCH_CLOSING || phase == OPERATION_PHOTOBOOK_CLOSING ||
        phase == OPERATION_PHOTOBOOK_ERASING || phase == OPERATION_PHOTOBOOK_FILTER_STOPPING ||
        (deadline && (int)(FM_FocalHost_timestampMs() - deadline) < 0)) {
        FM_FocalHost_wait(1);
        FM_FocalHost_schedule();
    }
}

static void operation_button(void *context, unsigned int index)
{
    (void)context;
    request_operation_key(index ? X70_MENU_DRIVER_BACK : X70_MENU_DRIVER_CONFIRM);
}

static void playback_edit_view(const struct FM_MenuView *view, int resize)
{
    FOCAL_COMPONENT(playback_edit_view) {
        const Clay_ElementId page = FOCAL_ID("playback edit");
        const struct Focal_KeyActionRowDelegate delegate = {.selected = operation_button};
        const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = phase == OPERATION_CONFIRMING ? "SAVE" : "NEXT"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"},
        };
        struct Focal_Row title = {0};
        if (resize) (void)Focalized_MenuRows_describe(view->id, &title);
        Focal_textSet(&title.label, resize ? (phase == OPERATION_SAVING ? "SAVING" : "RESIZE") :
                      FM_MenuNode_title(view->node));
        CLAY(page, {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            if (operation_takes_input())
                FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 2, .placement = FOCAL_KEY_ACTION_BAR,
                                     .anchor = page.id, .delegate = &delegate);
        }
    }
}

void MenuCrop(const struct FM_MenuView *view) { playback_edit_view(view, 0); }
void MenuResize(const struct FM_MenuView *view) { playback_edit_view(view, 1); }

void MenuRotate(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuRotate) {
        const Clay_ElementId page = FOCAL_ID("image rotate");
        const struct Focal_KeyActionRowDelegate delegate = {.selected = rotate_button};
        const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SAVE"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_INLINE, .text = "UP ROTATE LEFT"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_INLINE, .text = "DOWN ROTATE RIGHT"},
        };
        struct Focal_Row title = {0};
        Focal_textSet(&title.label, FM_MenuNode_title(view->node));
        CLAY(page, {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                              .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            if (operation_takes_input())
                FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 4, .placement = FOCAL_KEY_ACTION_BAR,
                                     .anchor = page.id, .delegate = &delegate);
        }
    }
}

void MenuSlideShow(const struct FM_MenuView *view)
{
    (void)view;
    FOCAL_COMPONENT(MenuSlideShow) {
        const Clay_ElementId page = FOCAL_ID("slide show");
        const struct Focal_KeyActionRowDelegate delegate = {.selected = operation_button};
        const struct Focal_FooterHint hint = {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "STOP"};
        CLAY(page, {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
            if (phase == OPERATION_SHOWING_SLIDES)
                FOCAL_KEY_ACTION_ROW(.hints = &hint, .count = 1, .placement = FOCAL_KEY_ACTION_BAR,
                                     .anchor = page.id, .delegate = &delegate);
        }
    }
}

static void format_print_quantity(char *text, unsigned int width, unsigned int value)
{
    text[width] = '\0';
    while (width) {
        text[--width] = '0' + value % 10;
        value /= 10;
    }
}

void MenuPrintOrder(const struct FM_MenuView *view)
{
    (void)view;
    FOCAL_COMPONENT(MenuPrintOrder) {
        const Clay_ElementId page = FOCAL_ID("print order");
        const struct Focal_KeyActionRowDelegate delegate = {.selected = operation_button};
        const int editing = phase == OPERATION_PRINT_ORDER_EDIT;
        const int review = phase == OPERATION_PRINT_ORDER_REVIEW;
        const int reset = phase == OPERATION_PRINT_ORDER_RESET;
        const int replace = phase == OPERATION_PRINT_ORDER_REPLACE;
        const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM,
             .text = review ? "DONE" : reset ? "RESET" : replace ? "REPLACE" : "SET"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"},
        };
        struct Focal_Row title = {0};
        Focal_textSet(&title.label, "PRINT ORDER");
        CLAY(page, {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            if (reset || replace) {
                FOCAL_GROUP("confirm order", .rounded = true) {
                    FOCAL_GROUP_ROW("confirm", .label = reset ? "RESET ALL PRINT ORDERS?" :
                                                              "REPLACE EXISTING PRINT ORDER?");
                }
            }
            if (editing || review) {
                char copies[3], total[6];
                format_print_quantity(copies, 2, print_copies);
                format_print_quantity(total, 5, print_total);
                FOCAL_GROUP("order quantities", .rounded = true) {
                    if (editing) FOCAL_GROUP_ROW("copies", .label = "COPIES", .value = copies);
                    FOCAL_GROUP_ROW("total", .label = "TOTAL SHEETS", .value = total);
                }
            }
            if (operation_takes_input())
                FOCAL_KEY_ACTION_ROW(.hints = hints, .count = review ? 1 : 2,
                                     .placement = FOCAL_KEY_ACTION_BAR, .anchor = page.id,
                                     .delegate = &delegate);
        }
    }
}

static void search_results_button(void *context, unsigned int index)
{
    (void)context;
    if (search_action) return;
    if (index) search_results_back();
    else search_results_activate();
}

static const struct Focal_KeyActionRowDelegate search_results_delegate = {.selected = search_results_button};
static const struct Focal_FooterHint search_results_hints[] = {
    {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "ACTIONS"},
    {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"},
};

static void search_result_actions(void)
{
    static const char *const labels[][5] = {
        [SEARCH_ACTIONS] = {"ERASE", "PROTECT", "SLIDE SHOW", "EXIT SEARCH"},
        [SEARCH_ERASE] = {"FRAME", "ALL FRAMES"},
        [SEARCH_PROTECT] = {"FRAME", "SET ALL", "RESET ALL"},
        [SEARCH_SLIDES] = {"NORMAL \xef\x82\x8e", "NORMAL", "FADE-IN \xef\x82\x8e", "FADE-IN", "MULTIPLE"},
        [SEARCH_CONFIRM] = {"CANCEL", "OK"},
    };
    static const char *const titles[] = {
        [SEARCH_ACTIONS] = "IMAGE SEARCH",
        [SEARCH_ERASE] = "ERASE",
        [SEARCH_PROTECT] = "PROTECT",
        [SEARCH_SLIDES] = "SLIDE SHOW",
    };
    static const char *const questions[] = {
        [SEARCH_ERASE_FRAME] = "ERASE THIS FRAME?",
        [SEARCH_ERASE_ALL] = "ERASE ALL MATCHING FRAMES?",
        [SEARCH_PROTECT_FRAME] = "CHANGE FRAME PROTECTION?",
        [SEARCH_PROTECT_ALL] = "PROTECT ALL MATCHING FRAMES?",
        [SEARCH_UNPROTECT_ALL] = "UNPROTECT ALL MATCHING FRAMES?",
    };
    FOCAL_COMPONENT(search_result_actions) {
        const enum search_panel panel = search_panel;
        const Clay_ElementId page = FOCAL_ID("actions");
        const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SELECT"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"},
        };
        struct Focal_Row title = {0};
        Focal_textSet(&title.label, panel == SEARCH_CONFIRM ? questions[search_confirm_action] : titles[panel]);
        CLAY(page, {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                              .layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            CLAY(FOCAL_ID("rows"), {.layout = {.sizing = {CLAY_SIZING_FIXED(225), CLAY_SIZING_FIT(0)}}}) {
                FOCAL_GROUP("actions", .rounded = true) {
                    for (unsigned int i = 0; i < 5 && labels[panel][i]; ++i) {
                        FOCAL_KEYED(i) {
                            FOCAL_GROUP_ROW("row", .label = labels[panel][i], .focused = search_focus == i,
                                            .checked = search_focus == i);
                        }
                    }
                }
            }
            if (!search_action)
                FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 2, .placement = FOCAL_KEY_ACTION_BAR,
                                     .anchor = page.id, .delegate = &search_results_delegate);
        }
    }
}

static int draw_search_operation(const struct FM_MenuView *view)
{
    if (search_slides) {
        MenuSlideShow(view);
        return 1;
    }
    if (search_results_active() && search_panel != SEARCH_PHOTO) {
        search_result_actions();
        return 1;
    }
    return 0;
}

static void date_search_button(void *context, unsigned int index)
{
    (void)context;
    request_operation_key(index || phase == OPERATION_SEARCH_RESULTS ?
                          X70_MENU_DRIVER_BACK : X70_MENU_DRIVER_CONFIRM);
}

void MenuDateSearch(const struct FM_MenuView *view)
{
    if (draw_search_operation(view)) return;
    if (operation == FOCALIZED_OPERATION_PHOTOBOOK && book_source == PHOTOBOOK_DATES &&
        (phase == OPERATION_PHOTOBOOK_CHOOSER || phase == OPERATION_PHOTOBOOK_SELECTING ||
         phase == OPERATION_PHOTOBOOK_CLOSING)) {
        MenuPhotobook(view);
        return;
    }
    FOCAL_COMPONENT(MenuDateSearch) {
        const Clay_ElementId page = FOCAL_ID("date search");
        const struct Focal_KeyActionRowDelegate delegate = {.selected = date_search_button};
        const struct Focal_FooterHint accept = {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SEARCH"};
        const struct Focal_FooterHint back = {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"};
        const struct Focal_FooterHint picker_hints[] = {accept, back};
        const int results = phase == OPERATION_SEARCH_RESULTS;
        struct Focal_Row title = {0};
        Focal_textSet(&title.label, results ? "IMAGE SEARCH" : "BY DATE");
        CLAY(page, {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            if (phase == OPERATION_DATE_SEARCH_PICKER || results) {
                CLAY(FOCAL_ID("date list"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(225), CLAY_SIZING_FIT(0)}},
                }) {
                    FOCAL_GROUP("dates", .rounded = true) {
                        for (unsigned int i = 0; i < search_dates.count; ++i) {
                            const unsigned int kind = search_dates.rows[i].kind;
                            if ((kind != 1 && kind != 2) || (results && i != search_dates.selected))
                                continue;
                            char label[11];
                            const unsigned int length = kind == 1 ? 4 : 10;
                            memcpy(label, search_dates.rows[i].date, length);
                            label[length] = '\0';
                            FOCAL_KEYED(i) {
                                FOCAL_GROUP_ROW("date", .label = label,
                                                .checked = !results && i == search_dates.selected);
                            }
                        }
                    }
                }
            }
            if (operation_takes_input())
                FOCAL_KEY_ACTION_ROW(.hints = results ? search_results_hints : picker_hints,
                                     .count = 2, .placement = FOCAL_KEY_ACTION_BAR, .anchor = page.id,
                                     .delegate = results ? &search_results_delegate : &delegate);
        }
    }
}

static void read_search_picker(struct search_picker *picker, FM_MenuId page)
{
    const struct x70_menu_node *parent;
    unsigned int opening;
    if (!FM_StockMenu_nativeRow(page, &parent, &opening) || !parent->children_18) return;
    const struct x70_menu_child *child = &parent->children_18[opening];
    if ((unsigned int)child->key >= sizeof(search_categories) / sizeof(*search_categories)) return;
    const struct search_category *category = &search_categories[child->key];
    if (!category->group) return;
    if (picker->table == child->node && picker->count) return;
    picker->table = child->node;
    picker->category = category;
    picker->count = picker->selected = 0;
    const unsigned int rows = x70_menu_node_raw_count(child->node);
    for (unsigned int i = 0; i < rows && picker->count < MAX_SEARCH_CHOICES; ++i) {
        struct x70_menu_row row;
        if (x70_menu_node_raw_row(child->node, i, &row) != 1 || row.status >= 2 ||
            row.key >= MAX_SEARCH_CHOICES || category->predicates[row.key] < 0) continue;
        if (row.key == category->initial_key) picker->selected = picker->count;
        picker->choices[picker->count].key = row.key;
        picker->choices[picker->count++].resource = row.label;
    }
}

static void start_filter_search(const struct search_picker *picker)
{
    if (!picker->count || !can_open_operation()) return;
    filter_book_slot = picker->book_slot;
    search_group = picker->category->group;
    search_predicate = (unsigned char)picker->category->predicates[picker->choices[picker->selected].key];
    filter_search_cancel = filter_search_empty = filter_search_posted = 0;
    (void)queue_operation(FOCALIZED_OPERATION_SEARCH_FILTER);
}

static void filter_search_button(void *context, unsigned int index)
{
    const struct search_picker *picker = context;
    if (!index && phase == OPERATION_IDLE && picker->count) start_filter_search(picker);
    else if (phase != OPERATION_IDLE) (void)Focalized_playbackOperationBack();
    else Focalized_MenuStack_requestBack();
}

static int filter_search_picker_input(void *context, uint16_t layer, const struct Focal_Event *event)
{
    (void)layer;
    struct search_picker *picker = context;
    if (phase != OPERATION_IDLE || !picker->count) return 0;
    if (event->kind == FOCAL_ACTIVATE) {
        start_filter_search(picker);
        return 1;
    }
    if (event->kind == FOCAL_MOVE && event->direction == FOCAL_UP)
        picker->selected = (picker->selected + picker->count - 1) % picker->count;
    else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_DOWN)
        picker->selected = (picker->selected + 1) % picker->count;
    else return 0;
    Focal_relayout(picker);
    return 1;
}

static void search_choice_row(const struct search_picker *picker, unsigned int index, int focused)
{
    const unsigned int key = picker->choices[index].key;
    const unsigned int resource = picker->choices[index].resource;
    const char *label = x70_action_resource_caption(resource, 0);
    /* Fuji's rated choices all name one star artwork. The choice key
     * supplies the count, from key 0 (one star) to key 4 (five stars). */
    char stars[] = "\xef\x84\x92\xef\x84\x92\xef\x84\x92\xef\x84\x92\xef\x84\x92";
    if (resource == 0xff00064e && key < 5) {
        stars[3 * (key + 1)] = '\0';
        label = stars;
    }
    if (label && *label) {
        FOCAL_GROUP_ROW("choice", .label = label, .focused = focused, .checked = focused);
    } else {
        struct Focal_Row row = {0};
        const unsigned int artwork = x70_action_resource_artwork(resource);
        if (artwork >= 0xf000u && artwork <= 0xfaffu) row.icon_glyph = artwork;
        else row.icon_vector = artwork;
        FOCAL_GROUP_ROW("choice", .menu_row = &row, .focused = focused);
    }
}

void MenuImageSearchFilter(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuImageSearchFilter) {
        struct search_picker *picker = FOCAL_STATE(struct search_picker);
        if (!picker || draw_search_operation(view)) return;
        if (operation == FOCALIZED_OPERATION_PHOTOBOOK && book_source == PHOTOBOOK_FILTERED &&
            phase != OPERATION_IDLE) {
            MenuPhotobook(view);
            return;
        }
        read_search_picker(picker, view->id);
        picker->book_slot = photobook_slot(Focalized_MenuStack_photobookFilterOwner(view->id));
        const Clay_ElementId page = FOCAL_ID("image search");
        const struct Focal_KeyActionRowDelegate delegate = {.selected = filter_search_button};
        const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SEARCH"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"},
        };
        const int choosing = phase == OPERATION_IDLE && picker->count;
        const int empty = phase == OPERATION_FILTER_SEARCH_EMPTY;
        struct Focal_Row title = {0};
        Focal_textSet(&title.label, FM_MenuNode_title(view->node));
        FOCAL_LAYER(page,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .interactive = true) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            CLAY(FOCAL_ID("filter"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(225), CLAY_SIZING_FIT(0)}},
            }) {
                FOCAL_GROUP("choices", .rounded = true) {
                    if (empty) FOCAL_GROUP_ROW("empty", .label = "NO MATCHING IMAGES");
                    else if (choosing) {
                        for (unsigned int i = 0; i < picker->count; ++i) {
                            FOCAL_KEYED(i) {
                                search_choice_row(picker, i, picker->selected == i);
                            }
                        }
                    } else if (picker->count) {
                        search_choice_row(picker, picker->selected, 0);
                    }
                }
            }
            const int results = search_results_active();
            FOCAL_KEY_ACTION_ROW(.hints = results ? search_results_hints : choosing ? hints : hints + 1,
                                 .count = choosing || results ? 2 : 1, .placement = FOCAL_KEY_ACTION_BAR,
                                 .anchor = page.id, .delegate = results ? &search_results_delegate : &delegate,
                                 .context = picker);
        }
        Focal_own(page.id, filter_search_picker_input, 0, 0, picker);
        Focal_focus(page.id, 0);
    }
}

static void photobook_button(void *context, unsigned int index)
{
    (void)context;
    if (!operation_takes_input() || book_command) return;
    if (index == 0) photobook_activate();
    else if (index == 1) photobook_back();
    else if (book_panel == PHOTOBOOK_PHOTOS && book_source != PHOTOBOOK_SAVED)
        request_operation_key(index == 2 ? X70_MENU_DRIVER_UP : X70_MENU_DRIVER_DOWN);
}

void MenuPhotobook(const struct FM_MenuView *view)
{
    (void)view;
    FOCAL_COMPONENT(MenuPhotobook) {
        const Clay_ElementId page = FOCAL_ID("photobook");
        const enum photobook_panel panel = book_panel;
        const int preview = book_source == PHOTOBOOK_SAVED;
        const int confirming = panel == PHOTOBOOK_CONFIRM_ALL || panel == PHOTOBOOK_CONFIRM_ERASE;
        const struct Focal_KeyActionRowDelegate delegate = {.selected = photobook_button};
        const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = panel == PHOTOBOOK_PHOTOS ? "OPTIONS" : "SELECT"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL,
             .text = panel == PHOTOBOOK_PHOTOS && book_source == PHOTOBOOK_ALL ? "DONE" : "BACK"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_INLINE, .text = "UP SELECT"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_INLINE, .text = "DOWN COVER"},
        };
        char label[] = "BOOK 1";
        label[sizeof label - 2] = (char)('1' + option_key);
        struct Focal_Row title = {0};
        const char *heading = label;
        if (phase == OPERATION_PHOTOBOOK_ERASING) heading = "ERASING BOOK";
        else if (panel == PHOTOBOOK_CONFIRM_ERASE) heading = "ERASE THIS BOOK?";
        else if (panel == PHOTOBOOK_CONFIRM_ALL) heading = "SELECT ALL PHOTOS?";
        Focal_textSet(&title.label, heading);
        if (panel == PHOTOBOOK_PHOTOS && phase != OPERATION_PHOTOBOOK_ERASING) {
            char selected[] = "000 SELECTED";
            format_print_quantity(selected, 3, book_selected_photos);
            selected[3] = ' ';
            const unsigned int leading_zeroes = book_selected_photos < 10 ? 2 : book_selected_photos < 100;
            Focal_textSet(&title.value, selected + leading_zeroes);
        }
        CLAY(page, {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            FOCAL_FULL_PAGE_TITLE(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
            if (panel != PHOTOBOOK_PHOTOS) {
                CLAY(FOCAL_ID("photobook options"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(252), CLAY_SIZING_FIT(0)}},
                }) {
                    FOCAL_GROUP("options", .rounded = true) {
                        FOCAL_GROUP_ROW("first", .label = confirming ? "CANCEL" : preview ? "EDIT" : "SELECT ALL",
                                        .focused = !book_focus, .checked = !book_focus);
                        FOCAL_GROUP_ROW("last", .label = preview ? "ERASE" :
                                        confirming ? "SELECT ALL" : "COMPLETE PHOTOBOOK",
                                        .focused = book_focus, .checked = book_focus);
                    }
                }
            }
            if (operation_takes_input() && !book_command)
                FOCAL_KEY_ACTION_ROW(.hints = hints, .count = panel == PHOTOBOOK_PHOTOS && !preview ? 4 : 2,
                                     .placement = FOCAL_KEY_ACTION_BAR,
                                     .anchor = page.id, .delegate = &delegate);
        }
    }
}
FM_MENU_VIEW(MenuCrop);
FM_MENU_VIEW(MenuRotate);
FM_MENU_VIEW(MenuResize);
FM_MENU_VIEW(MenuSlideShow);
FM_MENU_VIEW(MenuPrintOrder);
FM_MENU_VIEW(MenuDateSearch);
FM_MENU_VIEW(MenuImageSearchFilter);
FM_MENU_VIEW(MenuPhotobook);
