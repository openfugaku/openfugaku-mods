/* Shooting shortcuts presented on live view by Focalized UI. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_menu_declarations.h"
#include "fm_menu_declare.h"
#include "fm_mod_menu.h"
#include "fm_stock_action.h"
#include "fm_stock_settings_exr2.h"
#include "fm_stock_menu_native.h"
#include "api.h"
#include "direct_actions.h"
#include "native_state_target.h"
#include "session_internal.h"
#include "shooting_shortcuts.h"
#include "menu_live_picker.h"
#include "stock_screen_facts.h"
#include "target_facts.generated.h"
#include "ui/record/frame_policy.h"
#include "x70_action_resources.h"
#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "x70_qfn.h"
#include "x70_stock_menu.h"
#include "../lib/resources/qfn-stock/stock_actions.h"
#include <string.h>

static void shortcut_option(const struct fujimod_action *action, int index, struct FM_ActionOption *out,
                            const char *const *labels, unsigned int label_count)
{
    const unsigned int key = action_key(action, (unsigned int)index);
    const unsigned int icon = action_artwork(action, key);
    out->key = key;
    out->allowed = action_allowed(action, key);
    action_caption(action, key, out->caption.utf8, sizeof out->caption.utf8);
    /* A stock caption can contain only its icon. */
    if (!out->caption.utf8[0] && key < label_count && labels[key]) {
        const char *label = labels[key];
        memcpy(out->caption.utf8, label, strlen(label) + 1);
    }
    if (icon) out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, icon};
}

static const char *const af_mode_labels[] = {
    [0] = "WIDE/TRACKING", [2] = "SINGLE POINT", [3] = "ZONE",
};
static const char *const selftimer_labels[] = {
    [0] = "10 SEC", [1] = "2 SEC", [2] = "OFF",
};
static const char *const flash_labels[] = {
    [0] = "AUTO FLASH", [1] = "FORCED FLASH", [2] = "SUPPRESSED FLASH",
    [3] = "SLOW SYNCHRO", [4] = "FORCED FLASH WITH RED-EYE REMOVAL",
    [5] = "AUTO FLASH WITH RED-EYE REMOVAL", [6] = "SLOW SYNCHRO WITH RED-EYE REMOVAL",
    [7] = "REAR CURTAIN SYNC", [8] = "REAR CURTAIN SYNC WITH RED-EYE REMOVAL",
    [9] = "COMMANDER", [10] = "EXTERNAL FLASH",
};

/* These declared pickers differ in their native setting and accessible
 * captions. The same stock Q/Fn action handles the choices and transaction. */
#define STOCK_SHORTCUT_HANDLERS(name, setting, labels) \
    static int name##_current(uint32_t item) \
    { (void)item; return (int)action_current(qfn_stock_action_for_setting(setting)); } \
    static int name##_count(uint32_t item) \
    { (void)item; return (int)action_count(qfn_stock_action_for_setting(setting)); } \
    static enum FM_Result name##_apply(uint32_t item, int key) \
    { \
        (void)item; \
        return action_apply(qfn_stock_action_for_setting(setting), (unsigned int)key) ? \
            FM_Result_DONE : FM_Result_REJECTED; \
    } \
    static void name##_option(uint32_t item, int index, struct FM_ActionOption *out) \
    { \
        (void)item; \
        shortcut_option(qfn_stock_action_for_setting(setting), index, out, labels, \
                        sizeof labels / sizeof labels[0]); \
    }

STOCK_SHORTCUT_HANDLERS(af_mode, FOCALIZED_SETP_FOCUS, af_mode_labels)
STOCK_SHORTCUT_HANDLERS(selftimer, FOCALIZED_SETP_SELFTIMER, selftimer_labels)
STOCK_SHORTCUT_HANDLERS(flash, FOCALIZED_SETP_FLASH, flash_labels)

FM_ACTION(focalized_af_mode, .label = "AF MODE", .read = af_mode_current, .write = af_mode_apply,
    .count = af_mode_count, .option = af_mode_option, .option_limit = 3);
FM_MENU(focalized_af_mode_picker, VALUE(focalized_af_mode), INTERFACE);
FM_ACTION(focalized_selftimer, .label = "SELF-TIMER", .read = selftimer_current, .write = selftimer_apply,
    .count = selftimer_count, .option = selftimer_option, .option_limit = 3);
FM_MENU(focalized_selftimer_picker, VALUE(focalized_selftimer), INTERFACE);
FM_ACTION(focalized_flash_mode, .label = "FLASH MODE", .read = flash_current, .write = flash_apply,
    .count = flash_count, .option = flash_option, .option_limit = 10);
FM_MENU(focalized_flash_mode_picker, VALUE(focalized_flash_mode), INTERFACE);

#if FOCALIZED_FOCAL_OWNED_CONTROLLERS
FM_MENU(focalized_native_fn, PAGE("FUNCTION",
    ROWS(Focalized_nativeFnCount, Focalized_nativeFnNode)), INTERFACE);

int Focalized_openShootingPicker(FM_MenuId value)
{
    if (value == FM_MENU_NONE || Focalized_SessionState() != FOCALIZED_SESSION_CLOSED ||
        Focalized_sessionStockFocus() != FOCALIZED_INPUT_SHOOTING) return 0;
    struct Focalized_AppOpening place = {
        .root = value, .row = FM_MENU_NONE, .option = FM_ACTION_NONE,
    };
    return Focalized_sessionOpenAt(place, Focalized_sessionStockOpeningRoot(), 0) == 0;
}

extern struct shared_frame_policy frame_policy;

/* Stock's press arms the timer and records its button. The timer notification
 * can carry the previous key's phase, so dispatch it by event code. */
int Focalized_openFnHold(unsigned int event)
{
    if (event != FOCALIZED_UI_EVENT_FN_HOLD ||
        Focalized_sessionStockFocus() != FOCALIZED_INPUT_SHOOTING ||
        ui_record_parameter_has_pending_change(0x56) ||
        ui_record_parameter_has_pending_change(0) ||
        ui_compute_function_lock_override(FOCALIZED_FN_HOLD_LOCK_SELECTOR)) return 0;

    unsigned int button = FM_StockSettingsExr2_fnButton();
    volatile unsigned int *requests = (volatile unsigned int *)
        ((uintptr_t)&frame_policy + FOCALIZED_FN_REQUEST_FLAGS_OFFSET);
    if (button >= X70_QFN_BUTTONS || requests[button] != 1) return 0;

    const struct x70_menu_node *buttons = (const void *)ui_qfn_fn_buttons_node;
    FM_MenuId row = FM_StockMenu_rowId(buttons, button);
    /* Holding a button edits its assignment over the actual button page. */
    struct Focalized_AppOpening place = {
        .root = FM_StockMenu_id(buttons), .path = {row}, .depth = 1, .close_picker = 1,
        .row = FM_MENU_NONE, .option = FM_ACTION_NONE,
    };
    if (row == FM_MENU_NONE || Focalized_SessionState() != FOCALIZED_SESSION_CLOSED ||
        Focalized_sessionOpenAt(place, Focalized_sessionStockOpeningRoot(), 0))
        return 0;
    requests[button] = 0;
    return 1;
}

/* The shortcut role selects both the transaction and the stock wheel
 * resources. The main menu can present the same action in a row popup. */
struct shooting_choice {
    int role;
    unsigned int setting;
    FM_MenuId value;
    FM_StockMenuPlace place;
};

static const struct shooting_choice shooting_choices[] = {
    {0x85, FOCALIZED_SETP_ISO, .place = FM_STOCK_MENU_PLACE_ISO},
    {0x86, FOCALIZED_SETP_SELFTIMER, .value = FM_MENU_focalized_selftimer_picker},
    {0x8a, FOCALIZED_SETP_FILM_SIM, .place = FM_STOCK_MENU_PLACE_SHOOTING_FILM_SIMULATION},
    {0x8b, FOCALIZED_SETP_FOCUS, .value = FM_MENU_focalized_af_mode_picker},
    {0x96, FOCALIZED_SETP_WB, .place = FM_STOCK_MENU_PLACE_WHITE_BALANCE},
    {0xa3, FOCALIZED_SETP_FLASH, .value = FM_MENU_focalized_flash_mode_picker},
};

static FM_MenuId shooting_value(const struct shooting_choice *choice)
{
    return choice->place ? FM_Menu_placeId(choice->place) : choice->value;
}

static const struct shooting_choice *choice_for_value(FM_MenuId value)
{
    for (unsigned int i = 0; i < sizeof shooting_choices / sizeof shooting_choices[0]; ++i)
        if (shooting_value(&shooting_choices[i]) == value) return &shooting_choices[i];
    return 0;
}

static struct {
    struct x70_menu_row row;
    struct x70_menu_node detached_node;
    uint16_t generation;
    unsigned char active, committed;
} native_picker;

static void copy_native_caption(char *out, size_t capacity, const char *caption)
{
    size_t length = strlen(caption);
    if (length >= capacity) length = capacity - 1;
    memcpy(out, caption, length);
    out[length] = 0;
}

static FM_ActionId native_picker_action(void)
{
    return FM_Id_make(FM_ID_FOCAL_STOCK_FN_PICKER, native_picker.generation);
}

static int native_picker_active(FM_ActionId id)
{
    return native_picker.active && id == native_picker_action();
}

static enum FM_Result native_picker_get(void *self, FM_ActionId id, struct FM_Action *out)
{
    (void)self;
    if (!native_picker_active(id)) return FM_Result_REJECTED;
    const struct x70_menu_row *row = &native_picker.row;
    const char *label = x70_action_resource_caption(row->label, 0);
    memset(out, 0, sizeof *out);
    out->kind = FM_ActionKind_CHOICE;
    out->enabled = true;
    out->busy = FM_StockAction_liveBusy(row) != 0;
    out->count = (int)x70_menu_node_option_count(row->child);
    out->current = FM_StockAction_liveCurrent(row);
    copy_native_caption(out->label.utf8, sizeof out->label.utf8, label);
    return FM_Result_DONE;
}

static enum FM_Result native_picker_option(void *self, FM_ActionId id, int index,
                                           struct FM_ActionOption *out)
{
    (void)self;
    if (!native_picker_active(id) || index < 0) return FM_Result_REJECTED;
    const struct x70_menu_row *row = &native_picker.row;
    const uint32_t key = x70_menu_node_option_key(row->child, (unsigned int)index);
    if (key == FM_ACTION_NONE) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->key = key;
    out->allowed = ui_setting_availability(row->setting, key) < 2;
    x70_menu_node_option_caption(row->child, key, 1, out->caption.utf8, sizeof out->caption.utf8);
    if (!out->caption.utf8[0])
        action_caption(row->choice, key, out->caption.utf8, sizeof out->caption.utf8);
    const unsigned int artwork = x70_menu_node_option_artwork(row->child, key);
    if (artwork) out->artwork = (struct FM_Icon){FM_IconKind_ARTWORK, artwork};
    return FM_Result_DONE;
}

static enum FM_Result native_picker_preview(void *self, FM_ActionId id, uint32_t key)
{
    (void)self;
    if (!native_picker_active(id)) return FM_Result_REJECTED;
    const struct x70_menu_row *row = &native_picker.row;
    if (key != FM_ACTION_NONE && (x70_menu_node_option_shown(row->child, key) < 0 ||
                                  ui_setting_availability(row->setting, key) >= 2))
        return FM_Result_REJECTED;
    return FM_StockAction_liveChange(row, key, false) ? FM_Result_DONE : FM_Result_REJECTED;
}

static enum FM_Result native_picker_apply(void *self, FM_ActionId id, uint32_t key)
{
    (void)self;
    if (!native_picker_active(id)) return FM_Result_REJECTED;
    const struct x70_menu_row *row = &native_picker.row;
    if (x70_menu_node_option_shown(row->child, key) < 0 ||
        ui_setting_availability(row->setting, key) >= 2) return FM_Result_REJECTED;
    const enum FM_Result result = FM_StockAction_liveChange(row, key, true) ? FM_Result_DONE : FM_Result_REJECTED;
    if (result == FM_Result_DONE) native_picker.committed = 1;
    return result;
}

static const struct FM_ActionProvider native_picker_provider = {
    native_picker_get, native_picker_option, native_picker_preview, native_picker_apply,
};
static void register_native_picker(void)
{
    (void)FM_Action_registerProvider(&native_picker_provider,
                                     FM_ID_FOCAL_STOCK_FN_PICKER, FM_ID_FOCAL_STOCK_FN_PICKER);
}
FM_ON(FM_BootScreenOn, register_native_picker);

int Focalized_nativeFnCount(uint32_t parent)
{
    (void)parent;
    return native_picker.active;
}

void Focalized_nativeFnNode(uint32_t item, struct FM_MenuNode *out)
{
    (void)item;
    out->kind = FM_MenuKind_VALUE;
    out->action = native_picker_action();
    copy_native_caption(out->label.utf8, sizeof out->label.utf8,
                        x70_action_resource_caption(native_picker.row.label, 0));
}

void Focalized_nativeFnPickerEnd(void)
{
    if (native_picker.active && !native_picker.committed)
        (void)FM_StockAction_liveChange(&native_picker.row, FM_ACTION_NONE, false);
    native_picker.active = 0;
}

struct native_fn {
    unsigned int role, setting, assignment;
    unsigned char cycle;
    unsigned char ring; /* the detached Control Ring table, outside the stock Q/Fn catalog */
};

static const struct native_fn native_fn_values[] = {
    {0x87, FOCALIZED_SETP_PIXEL, 10, 0},
    {0x88, FOCALIZED_SETP_QUALITY, 11, 0},
    {0x89, FOCALIZED_SETP_DRANGE, 9, 0},
    {0x8c, FOCALIZED_SETP_FACEDETECT, 22, 1},
    {0x8f, FOCALIZED_SETP_PHOTOMETRYMODE, 13, 0},
    {0x99, FOCALIZED_SETP_LENS_CONV_SETTING, 36, 1},
    {0x9a, FOCALIZED_SETP_CUSTOM_SET_CALL, 21, 0},
    {0xa0, FOCALIZED_SETP_FLASH_COM, 39, 0},
    {0xa4, FOCALIZED_SETP_FILM_SIM_SET, 24, 1},
    {0xa9, FOCALIZED_SETP_SHUTTER_TYPE, 40, 1},
    {0xaa, FOCALIZED_SETP_THROUGH_EXP_PREV, 41, 1},
    /* X-E2: COMMAND DIAL swaps the rear dial between shutter speed and
     * aperture for lenses without an aperture ring. */
    {0xab, FOCALIZED_SETP_CMD_DIAL, 46, 1},
    {0xac, FOCALIZED_SETP_CTLRING_SET, 42, 0, 1},
};

static unsigned int native_ring_current(const struct fujimod_action *action)
{
    (void)action;
    return ui_setting_current_value(FOCALIZED_SETP_CTLRING_SET);
}

static void native_ring_caption(const struct fujimod_action *action, unsigned int key,
                                char *out, unsigned int capacity)
{
    /* Role 0xac supplies artwork without text in the native table. */
    static const char *const captions[] = {
        [0] = "DEFAULT", [2] = "ISO", [3] = "WHITE BALANCE",
        [4] = "FILM SIMULATION", [7] = "DIGITAL TELE-CONV.",
    };
    (void)action;
    if (!capacity || key >= sizeof captions / sizeof captions[0] || !captions[key]) return;
    copy_native_caption(out, capacity, captions[key]);
}

static const struct fujimod_action_ops native_ring_ops = {
    .current = native_ring_current,
    .caption = native_ring_caption,
};
static const struct fujimod_action native_ring_action = {.ops = &native_ring_ops};
static X70_SHARED unsigned int native_fn_request;

static unsigned int native_fn_label(unsigned int assignment)
{
    const struct x70_menu_node *node = (const void *)ui_qfn_fn_assignment_node;
    const struct x70_menu_child *child;
    const struct x70_menu_record *record;
    unsigned int raw = 0;
    while (x70_menu_child_next(node, &raw, &child, &record))
        if ((unsigned int)child->key == assignment && record)
            return (unsigned int)(record->word[1] ? record->word[1] : record->word[0]);
    return 0;
}

static void cycle_native_fn(const struct native_fn *fn, const struct x70_menu_node *node,
                            const struct fujimod_action *choice, unsigned int count)
{
    const uint32_t current = action_current(choice);
    unsigned int index = 0;
    while (index < count && x70_menu_node_option_key(node, index) != current) ++index;
    if (index == count) index = count - 1;
    for (unsigned int step = 1; step <= count; ++step) {
        const uint32_t key = x70_menu_node_option_key(node, (index + step) % count);
        if (key != FM_ACTION_NONE && key != current && ui_setting_availability(fn->setting, key) < 2) {
            (void)Focalized_directFnCycle(fn->setting, key, fn->role);
            return;
        }
    }
}

static void open_native_fn(void)
{
    const struct native_fn *fn = &native_fn_values[native_fn_request - 1u];
    __sync_lock_release(&native_fn_request);
    const struct x70_menu_node *node = menu_tree_roots[fn->role];
    const struct fujimod_action *choice = fn->ring ?
        &native_ring_action : qfn_stock_action_for_setting(fn->setting);
    if (!node || x70_menu_node_setting(node) != fn->setting || !choice ||
        Focalized_SessionState() != FOCALIZED_SESSION_CLOSED ||
        Focalized_sessionStockFocus() != FOCALIZED_INPUT_SHOOTING ||
        (native_picker.row.child && FM_StockAction_liveBusy(&native_picker.row))) return;
    const unsigned int count = x70_menu_node_option_count(node);
    if (!count) return;
    if (fn->cycle) {
        cycle_native_fn(fn, node, choice, count);
        return;
    }
    const unsigned int label = native_fn_label(fn->assignment);
    if (!label) return;
    /* The X70 shares Control Ring's node with Shooting. Fn closes role
     * 0xac with event 2 even though the shared table has a parent. */
    const struct x70_menu_node *transaction_node = node;
    if (node->parent_14) {
        native_picker.detached_node = *node;
        native_picker.detached_node.parent_14 = 0;
        transaction_node = &native_picker.detached_node;
    }
    native_picker.row = (struct x70_menu_row){
        .child = node, .node = transaction_node, .choice = choice,
        .setting = fn->setting, .label = label,
    };
    ++native_picker.generation;
    native_picker.active = 1;
    native_picker.committed = 0;
    if (!Focalized_openShootingPicker(FM_ModMenu_computedRow(FM_MENU_focalized_native_fn__rows, 0)))
        Focalized_nativeFnPickerEnd();
}

static int post_native_fn(int role, int cycle)
{
    for (unsigned int i = 0; i < sizeof native_fn_values / sizeof native_fn_values[0]; ++i) {
        if ((unsigned int)role != native_fn_values[i].role || cycle != native_fn_values[i].cycle)
            continue;
        if (!__sync_bool_compare_and_swap(&native_fn_request, 0, i + 1u)) return 0;
        if (!x70_menu_post(open_native_fn)) return 1;
        __sync_lock_release(&native_fn_request);
        return 0;
    }
    return 0;
}

int Focalized_postRecordFnCycle(int role)
{
    return post_native_fn(role, 1);
}

static void shooting_option(FM_MenuId row, const struct FM_ActionOption *option,
                            struct Focal_PickerOption *out)
{
    const struct shooting_choice *choice = choice_for_value(row);
    const struct x70_menu_node *table = choice ? menu_tree_roots[choice->role] : native_picker.row.child;
    Focalized_stockShortcutOption(table, option, out);
}

const struct Focalized_MenuLivePickerBody *Focalized_shootingPicker(FM_MenuId value)
{
    static const struct Focalized_MenuLivePickerBody preview = {
        .choice = shooting_option, .focus_marker_only = 1, .interaction = FOCALIZED_SHORTCUT_PREVIEW,
    };
    static const struct Focalized_MenuLivePickerBody choose = {
        .choice = shooting_option, .focus_marker_only = 1, .interaction = FOCALIZED_SHORTCUT_CONFIRM,
    };
    if (value == FM_MENU_focalized_drive_picker) return &Focalized_drivePicker;
    if (value == FM_ModMenu_computedRow(FM_MENU_focalized_native_fn__rows, 0)) return &preview;
    const struct shooting_choice *choice = choice_for_value(value);
    /* Film and WB already declare their own live views and transactions. */
    return choice && (!choice->place || choice->place == FM_STOCK_MENU_PLACE_ISO) ? &choose : 0;
}

static void open_shooting_choice(void)
{
    const struct shooting_choice *choice = &shooting_choices[native_fn_request - 1u];
    __sync_lock_release(&native_fn_request);
    const FM_MenuId id = shooting_value(choice);
    struct FM_MenuNode node;
    if (FM_Menu_getNode(id, &node) == FM_Result_DONE && node.kind == FM_MenuKind_VALUE &&
        node.status == FM_MenuStatus_ENABLED)
        Focalized_openShootingPicker(id);
}

int Focalized_postRecordShortcut(int role)
{
    /* X70 drive mods can replace this root with their own table. */
    if (role == 0x80) return !x70_menu_post(Focalized_openDriveShortcut);
    for (unsigned int i = 0; i < sizeof shooting_choices / sizeof shooting_choices[0]; ++i) {
        if (role != shooting_choices[i].role) continue;
        const unsigned int setting = shooting_choices[i].setting;
        if (x70_menu_node_setting(menu_tree_roots[role]) != setting ||
            !qfn_stock_action_for_setting(setting) ||
            !__sync_bool_compare_and_swap(&native_fn_request, 0, i + 1u)) return 0;
        if (!x70_menu_post(open_shooting_choice)) return 1;
        __sync_lock_release(&native_fn_request);
        return 0;
    }
    return post_native_fn(role, 0);
}
#endif
