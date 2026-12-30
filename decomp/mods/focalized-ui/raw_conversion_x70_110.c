#include "target_facts.generated.h"
#include "raw_conversion.h"

#ifdef FOCALIZED_RAW_SETTINGS_SCENE
#include "MenuStack.h"
#include "ShiftGrid.h"
#include "api.h"
#include "fm_menu_declare.h"
#include "focal_ui.h"
#include "menu_observation.h"
#include "menu_rows.h"
#include "resources.h"
#include "stock_screen_facts.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "fm_stock_action.h"
#include "input_profile.h"
#include "session.h"
#include "session_platform.h"
#include "stock_screen.h"
#include "x70_menu_driver.h"
#include "x70_menu_rows.h"

extern unsigned short overlay_current_event_reset_alias(void);
extern void ui_initialize_raw_conversion_settings(int force);

enum raw_phase {
    RAW_IDLE,
    RAW_OPENING,
    RAW_SETTINGS,
    RAW_PREVIEWING,
    RAW_PREVIEW,
    RAW_RETURNING,
    RAW_SAVING,
    RAW_EXITING,
};

static struct {
    enum raw_phase phase;
    unsigned int deadline;
    int abandon;
} raw;

enum {
    RAW_PREVIEW_SCENE = FOCALIZED_RAW_SETTINGS_SCENE + 1,
    RAW_TIMEOUT_MS = 8000,
    RAW_SETTING_ROOT = FOCALIZED_RAW_FIRST_SETTING - 1,
    RAW_SETTING_WHITE_BALANCE = FOCALIZED_RAW_FIRST_SETTING + 3,
    RAW_SETTING_KELVIN = FOCALIZED_RAW_FIRST_SETTING + 4,
    RAW_SETTING_SHIFT_RED = FOCALIZED_RAW_FIRST_SETTING + 6,
    RAW_SHIFT_RED_OFFSET = 0x14,
    RAW_SHIFT_UNITS = 20,
    RAW_REFLECT_KEY = 12,
};

FM_MenuId Focalized_rawMenuRow(void)
{
    return FM_Menu_placeId(FM_STOCK_MENU_PLACE_RAW_CONVERSION);
}

int Focalized_rawMenuActive(void) { return raw.phase != RAW_IDLE; }

static enum FM_Result raw_apply_setting(unsigned int setting, unsigned int key)
{
    if (raw.phase != RAW_SETTINGS) return FM_Result_REJECTED;
    void (*update)(unsigned int, unsigned int) =
        (void (*)(unsigned int, unsigned int))FOCALIZED_RAW_UPDATE_ADDRESS;
    update(setting, key);
    if (setting == RAW_SETTING_WHITE_BALANCE || setting == RAW_SETTING_KELVIN)
        Focalized_MenuStack_requestBackTo(Focalized_rawMenuRow());
    return FM_Result_DONE;
}

static enum FM_Result raw_apply(const struct x70_menu_row *row, uint32_t key)
{
    return raw_apply_setting(x70_menu_node_setting(row->child), key);
}

/* Presets are commands which take their setting from the parent table.
 * Color temperature instead opens the standard picker for the Kelvin table. */
static enum FM_Result raw_white_balance(const struct x70_menu_row *row, uint32_t key)
{
    if (key != FM_ACTION_NONE) return FM_Result_REJECTED;
    return raw_apply_setting(x70_menu_node_setting(row->parent), row->key);
}

static enum FM_Result raw_reflect(const struct x70_menu_row *row, uint32_t key)
{
    (void)row;
    if (raw.phase != RAW_SETTINGS || key != FM_ACTION_NONE) return FM_Result_REJECTED;
    ui_initialize_raw_conversion_settings(1);
    return FM_Result_DONE;
}

const struct FM_StockActionNative *Focalized_rawMenuAction(const struct x70_menu_row *row)
{
    static const struct FM_StockActionNative action = {.apply = raw_apply};
    static const struct FM_StockActionNative white_balance = {
        .command = true, .apply = raw_white_balance,
    };
    static const struct FM_StockActionNative reflect = {
        .command = true, .apply = raw_reflect,
    };
    if (raw.phase != RAW_SETTINGS) return 0;
    if (!row->child && row->kind == X70_MENU_ROW_NATIVE) {
        const unsigned int setting = x70_menu_node_setting(row->parent);
        if (setting == RAW_SETTING_WHITE_BALANCE) return &white_balance;
        if (setting == RAW_SETTING_ROOT && row->key == RAW_REFLECT_KEY) return &reflect;
    }
    const unsigned int setting = x70_menu_node_setting(row->child);
    const unsigned int index = setting - FOCALIZED_RAW_FIRST_SETTING;
    /* The WB SHIFT parent opens an editor and is not itself a choice. */
    return index <= 14u && index != 5u ? &action : 0;
}

#ifdef FOCALIZED_RAW_EDIT_BUFFER_ADDRESS
struct raw_shift {
    int opening[2], values[2];
    bool initialized;
    bool finished;
};

static const struct Focal_ShiftGrid raw_shift_grid = {.minimum = -9, .maximum = 9};

static void raw_shift_apply(unsigned int axis, int step)
{
    const unsigned int setting = RAW_SETTING_SHIFT_RED + axis;
    raw_apply_setting(setting, uicom_map_setting_code(setting, step * RAW_SHIFT_UNITS, 3, 0));
}

static void raw_shift_restore(void *context)
{
    struct raw_shift *shift = context;
    if (shift->finished || raw.phase != RAW_SETTINGS) return;
    for (unsigned int axis = 0; axis < 2; ++axis)
        if (shift->values[axis] != shift->opening[axis])
            raw_shift_apply(axis, shift->opening[axis]);
    shift->finished = true;
}

static void raw_shift_confirm(void *context, unsigned int action)
{
    struct raw_shift *shift = context;
    (void)action;
    shift->finished = true;
    Focalized_MenuStack_requestBack();
}

static int raw_shift_input(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct raw_shift *shift = context;
    (void)layer;
    if (shift->finished) return 1;
    if (event->kind == FOCAL_ACTIVATE) {
        raw_shift_confirm(shift, 0);
    } else if (event->kind == FOCAL_BACK) {
        raw_shift_restore(shift);
        Focalized_MenuStack_requestBack();
    } else if (event->kind == FOCAL_MOVE) {
        if (Focal_ShiftGrid_move(&raw_shift_grid, shift->values, event->direction)) {
            const unsigned int axis = event->direction == FOCAL_UP || event->direction == FOCAL_DOWN;
            raw_shift_apply(axis, shift->values[axis]);
            Focal_relayout(shift);
        }
    } else {
        return 0;
    }
    return 1;
}

static void MenuRawWhiteBalanceShift(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuRawWhiteBalanceShift) {
        struct raw_shift *shift = FOCAL_STATE(struct raw_shift);
        if (!shift || !view) return;
        if (!shift->initialized) {
            const volatile int *axes = (const volatile int *)
                (FOCALIZED_RAW_EDIT_BUFFER_ADDRESS + RAW_SHIFT_RED_OFFSET);
            for (unsigned int axis = 0; axis < 2; ++axis)
                shift->opening[axis] = shift->values[axis] = axes[axis] / RAW_SHIFT_UNITS;
            shift->initialized = true;
            Focal_onCleanup(shift, raw_shift_restore);
        }

        static const struct Focal_KeyActionRowDelegate delegate = {.selected = raw_shift_confirm};
        struct Focal_ShiftGridProps props = {
            .content = {
                .hint = {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
                .artwork = FOCALIZED_VECTOR_WHITE_BALANCE_SHIFT,
                .values = {shift->values[0], shift->values[1]},
                .minimum = raw_shift_grid.minimum, .maximum = raw_shift_grid.maximum,
            },
            .delegate = &delegate, .context = shift,
        };
        Focal_textSet(&props.content.title.label, FM_MenuNode_title(view->node));
        struct Focal_Text number;
        Focal_textSet(&props.content.caption, "R: ");
        Focalized_menuTextInteger(&number, shift->values[0]);
        Focalized_menuTextAppend(&props.content.caption, number.utf8);
        Focalized_menuTextAppend(&props.content.caption, "   B: ");
        Focalized_menuTextInteger(&number, shift->values[1]);
        Focalized_menuTextAppend(&props.content.caption, number.utf8);
        const Clay_ElementId screen = FOCAL_ID("raw-shift");
        FOCAL_LAYER(screen,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .interactive = true) {
            CLAY(FOCAL_ID("page"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                .backgroundColor = Focal_theme()->group.page,
            }) {
                Focal_ShiftGrid(props);
            }
        }
        Focal_own(screen.id, raw_shift_input, 0, 0, shift);
        Focal_focus(screen.id, 0);
        Focalized_MenuObservation_editor((uint32_t)(uintptr_t)&raw_shift_grid, 0, 2, shift->values);
    }
}
FM_MENU_VIEW(MenuRawWhiteBalanceShift);
#endif

static void raw_phase(enum raw_phase phase)
{
    raw.phase = phase;
    raw.deadline = FM_FocalHost_timestampMs() + RAW_TIMEOUT_MS;
    FM_FocalHost_changed();
    FM_FocalHost_schedule();
}

static int raw_request(enum x70_menu_driver_key key, enum raw_phase phase)
{
    if (x70_menu_driver_press(key, 0) != X70_MENU_DRIVER_WAITING) return 0;
    raw_phase(phase);
    return 1;
}

int Focalized_rawMenuBegin(void)
{
    struct FM_MenuNode node;
    if (Focalized_sessionStockFocus() != FOCALIZED_INPUT_PLAYBACK ||
        Focalized_sessionNativePlaybackHeld() ||
        FM_Menu_getNode(Focalized_rawMenuRow(), &node) != FM_Result_DONE ||
        node.status != FM_MenuStatus_ENABLED)
        return 0;
    raw.abandon = 0;
    return raw_request(X70_MENU_DRIVER_QUICK, RAW_OPENING);
}

void Focalized_rawMenuAbandon(void)
{
    if (!Focalized_rawMenuActive()) return;
    raw.abandon = 1;
    FM_FocalHost_schedule();
}

static void raw_finish(int saved)
{
    int abandon = raw.abandon;
    raw_phase(RAW_IDLE);
    if (abandon) return;
    if (saved) Focalized_MenuStack_requestClose();
    else Focalized_MenuStack_requestBack();
}

void Focalized_rawMenuTick(void)
{
    if (!Focalized_rawMenuActive()) return;
    const unsigned int scene = overlay_current_event_reset_alias();
    const int settings = scene == FOCALIZED_RAW_SETTINGS_SCENE;
    const int preview = scene == RAW_PREVIEW_SCENE;
    const int settled = x70_menu_driver_pressed();
    if (settled != X70_MENU_DRIVER_WAITING) {
        if (raw.phase == RAW_OPENING && settings) raw_phase(RAW_SETTINGS);
        else if (raw.phase == RAW_PREVIEWING && preview) raw_phase(RAW_PREVIEW);
        else if (raw.phase == RAW_RETURNING && settings) raw_phase(RAW_SETTINGS);
        else if ((raw.phase == RAW_EXITING || raw.phase == RAW_SAVING) &&
                 Focalized_sessionStockFocus() == FOCALIZED_INPUT_PLAYBACK) {
            raw_finish(raw.phase == RAW_SAVING);
            return;
        }
        if (raw.abandon && (raw.phase == RAW_SETTINGS || raw.phase == RAW_PREVIEW))
            (void)raw_request(X70_MENU_DRIVER_BACK, preview ? RAW_RETURNING : RAW_EXITING);
    }
    if (settled == X70_MENU_DRIVER_FAILED ||
        (raw.phase != RAW_SETTINGS && raw.phase != RAW_PREVIEW &&
         (int)(FM_FocalHost_timestampMs() - raw.deadline) >= 0)) {
        x70_menu_driver_reset();
        if (settings) raw_phase(RAW_SETTINGS);
        else if (preview) raw_phase(RAW_PREVIEW);
        else if (Focalized_sessionStockFocus() == FOCALIZED_INPUT_PLAYBACK) {
            raw_finish(0);
            return;
        } else {
            raw.deadline = FM_FocalHost_timestampMs() + RAW_TIMEOUT_MS;
        }
    }
    if (raw.abandon || (raw.phase != RAW_SETTINGS && raw.phase != RAW_PREVIEW)) {
        FM_FocalHost_wait(1);
        FM_FocalHost_schedule();
    }
}

int Focalized_rawMenuKey(const struct Focal_Event *event)
{
    if (!Focalized_rawMenuActive()) return 0;
    const int back = event->kind == FOCAL_BACK ||
        (event->kind == FOCAL_MOVE && event->direction == FOCAL_LEFT);
    const int leave = event->kind == FOCAL_KEY &&
        (event->key == FOCALIZED_KEY_CAPTURE || event->key == FOCALIZED_KEY_PLAYBACK);
    if (raw.phase == RAW_SETTINGS) {
        if (back || leave) (void)raw_request(X70_MENU_DRIVER_BACK, RAW_EXITING);
        else if (event->kind == FOCAL_KEY && event->key == FOCALIZED_KEY_QUICK_MENU)
            (void)raw_request(X70_MENU_DRIVER_QUICK, RAW_PREVIEWING);
        else return 0;
    } else if (raw.phase == RAW_PREVIEW) {
        if (back || leave) (void)raw_request(X70_MENU_DRIVER_BACK, RAW_RETURNING);
        else if (event->kind == FOCAL_ACTIVATE)
            (void)raw_request(X70_MENU_DRIVER_CONFIRM, RAW_SAVING);
    }
    return 1;
}

enum Focalized_RawView Focalized_rawMenuView(void)
{
    if (raw.phase == RAW_PREVIEW || raw.phase == RAW_RETURNING || raw.phase == RAW_SAVING)
        return FOCALIZED_RAW_PREVIEW;
    if (raw.phase == RAW_SETTINGS) return FOCALIZED_RAW_LIST;
    return FOCALIZED_RAW_WAIT;
}

static void raw_preview_action(void *context, unsigned int index)
{
    struct Focal_Event event = {.kind = index ? FOCAL_BACK : FOCAL_ACTIVATE};
    (void)context;
    (void)Focalized_rawMenuKey(&event);
}

void Focalized_rawMenuChrome(const char *title)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int preview = Focalized_rawMenuView() == FOCALIZED_RAW_PREVIEW;
    const Clay_ElementId body = FOCAL_ID("raw-body");
    const struct Focal_KeyActionRowDelegate delegate = {.selected = raw_preview_action};
    const struct Focal_FooterHint hints[] = {
        {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SAVE"},
        {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "BACK"},
    };
    struct Focal_Row header = {0};
    Focal_textSet(&header.label, title);
    CLAY(body, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = preview ? (Clay_Color){0} : theme->group.page,
    }) {
        FOCAL_FULL_PAGE_TITLE(.title = &header, .appearance = preview ?
            FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE : FOCAL_TITLE_APPEARANCE_FULL_PAGE);
        if (preview && raw.phase == RAW_PREVIEW)
            FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 2, .placement = FOCAL_KEY_ACTION_BAR,
                                 .anchor = body.id, .delegate = &delegate);
    }
}
#endif
