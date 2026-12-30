/* A value of the menu tree chosen on the toolkit's live picker: its options
 * on a wheel or rail over the live image. Focus can preview, OK applies
 * and leaves, and BACK ends the preview and leaves, or applies where the
 * body says stock's BACK keeps the choice. From an option that has one, OK
 * and RIGHT open the body's subsidiary picker, where OK applies. */
#include "MenuStack.h"

#include "LivePicker.h"
#include "ShiftGrid.h"
#include "Strokes.h"
#include "custom_wb.h"
#include "fm_action.h"
#include "fm_stock_display_preview.h"
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "fujimod_actions.h"
#include "input_profile.h"
#include "menu_live_picker.h"
#include "x70_icons.h"
#include "menu_observation.h"
#include "x70_action_resources.h"
#include <string.h>

/* The camera refuses a preview, an apply or a step of the grid while its
 * last change is landing. What it refused is asked again when a setting
 * lands or stock draws a frame. */
#define MENU_LIVE_PICKER_WAKE (FM_FOCAL_CHANGE_SETTINGS | FM_FOCAL_CHANGE_STOCK)
enum temperature_exit { TEMPERATURE_STAY, TEMPERATURE_BACK, TEMPERATURE_SHIFT };

struct menu_live_picker {
    FM_MenuId row;
    FM_ActionId action, variants;
    struct FM_ActionReading reading; /* the options as the wheel shows them */
    FM_MenuRevision read_at;   /* the menu's revision when it was read */
    const struct Focalized_MenuLivePickerBody *body;
    struct Focal_FocusRequest focus;
    struct Focalized_WhiteBalanceTemperature temperature;
    int temperature_index;
    enum temperature_exit temperature_exit;
    int index;                 /* the focused option, by its place */
    uint32_t key;              /* its key */
    uint32_t wanted;           /* the key to preview and apply: the focused
                                * option's, or FM_ACTION_NONE for none */
    uint32_t shown;            /* the key the action last previewed */
    uint32_t held_key;         /* the key the action holds */
    uint32_t opening_key;      /* the key it held when the picker opened */
    int held;                  /* its place, which the wheel marks, or -1 */
    int opened_on;             /* the place of opening_key, or -1 */
    int values[2], opening[2]; /* the shift grid, as asked for and as it opened */
    unsigned char opened;
    unsigned char applied;     /* the option was applied: nothing to restore */
    unsigned char accepting;   /* OK asked for an apply the action has not taken */
    unsigned char shift_open;
    unsigned char shift_owed;  /* the grid does not hold `values` yet */
    unsigned char shift_closing; /* BACK asked for the grid's values back */
    unsigned char handing_off; /* the option goes to a screen stock draws */
    unsigned char handed;      /* it has it: nothing to give back */
    unsigned char calibrating, custom_shift_requested;
    unsigned char editing;     /* the option's editor is drawn in place of the wheel */
    unsigned char detailed;    /* the grid or temperatures opened: BACK keeps them */
};

const struct Focalized_LiveVariants Focalized_autoWb = {
    "awb_priority", X70_ICON_WB_WHITE_PRIORITY, X70_ICON_WB_AMBIENCE_PRIORITY
};

void Focalized_autoWbSummary(struct FM_MenuNode *node)
{
    struct FM_Action action;
    if (FM_Action_get(FM_Action_find(Focalized_autoWb.action), &action) != FM_Result_DONE ||
        !action.enabled || !action.current || action.current >= 3) return;
    node->value_icon = (struct FM_Icon){FM_IconKind_ARTWORK,
        action.current == 1 ? Focalized_autoWb.before_icon : Focalized_autoWb.after_icon};
    node->value = (struct FM_Text){.resource = FM_TEXT_EMPTY};
}

/* The wheel puts action options 1 and 2 on either side of option 0.
 * Distinct wheel keys must never reach a camera's WB table or shift bank. */
enum { VARIANT_BEFORE = 0x10001, VARIANT_AFTER = 0x10002 };

static uint32_t native_key(const struct menu_live_picker *picker, uint32_t key)
{
    if (picker->variants == FM_ACTION_NONE) return key;
    return key == VARIANT_BEFORE || key == VARIANT_AFTER ? 0 : key;
}

static uint32_t variant_key(uint32_t key)
{
    return key == VARIANT_BEFORE ? 1 : key == VARIANT_AFTER ? 2 : 0;
}

static void variant_artwork(const struct Focalized_LiveVariants *variants, uint32_t key,
                            struct Focal_PickerOption *option)
{
    option->artwork = key == VARIANT_BEFORE ? variants->before_icon : variants->after_icon;
    option->artwork_width = option->artwork_height = 24;
    option->paint_set = 0;
}

static void expand_variants(struct menu_live_picker *picker, struct FM_Action *action)
{
    struct FM_Action variants;
    if (picker->variants == FM_ACTION_NONE) return;
    action->count += 2;
    if (action->current != 0) return;
    if (picker->shown != FM_ACTION_NONE && native_key(picker, picker->shown) == 0)
        action->current = picker->shown;
    else if (FM_Action_get(picker->variants, &variants) == FM_Result_DONE)
        action->current = variants.current == 1 ? VARIANT_BEFORE :
            variants.current == 2 ? VARIANT_AFTER : 0;
}

static enum FM_Result wheel_option(const struct menu_live_picker *picker, int index,
                                   struct FM_ActionOption *option)
{
    if (picker->variants == FM_ACTION_NONE) return FM_Action_getOption(picker->action, index, option);
    if (index >= 3) return FM_Action_getOption(picker->action, index - 2, option);
    if (FM_Action_getOption(picker->action, 0, option) != FM_Result_DONE)
        return FM_Result_REJECTED;
    option->key = index == 0 ? VARIANT_BEFORE : index == 2 ? VARIANT_AFTER : 0;
    return FM_Result_DONE;
}

static enum FM_Result show_choice(const struct menu_live_picker *picker, uint32_t key, int apply)
{
    const uint32_t stock = native_key(picker, key);
    enum FM_Result result = apply ? FM_Action_apply(picker->action, stock) :
                                   FM_Action_preview(picker->action, stock);
    if (result != FM_Result_DONE || picker->variants == FM_ACTION_NONE) return result;
    if (stock != 0) return FM_Action_preview(picker->variants, FM_ACTION_NONE);
    return apply ? FM_Action_apply(picker->variants, variant_key(key)) :
                   FM_Action_preview(picker->variants, variant_key(key));
}

/* The place of the option with `key` among the action's `count`, or -1. */
static int Focalized_MenuLivePicker_place(const struct menu_live_picker *picker,
                                          int count, uint32_t key)
{
    struct FM_ActionOption option;
    int index;
    for (index = 0; index < count; ++index)
        if (wheel_option(picker, index, &option) == FM_Result_DONE &&
            option.key == key) return index;
    return -1;
}

/* Focus is on option `index`; 0 when the action has none there. */
static int Focalized_MenuLivePicker_focus(struct menu_live_picker *picker,
                                          unsigned int index)
{
    struct FM_ActionOption option;
    if (wheel_option(picker, (int)index, &option) != FM_Result_DONE)
        return 0;
    picker->index = (int)index;
    picker->key = option.key;
    picker->wanted = option.allowed ? option.key : FM_ACTION_NONE;
    return 1;
}

/* ---- What the camera is asked for ------------------------------------ */

static void Focalized_MenuLivePicker_request(struct menu_live_picker *picker);
static int Focalized_MenuLivePicker_settle(void *state);
static void Focalized_MenuLivePicker_beginShift(struct menu_live_picker *picker);

static int Focalized_MenuLivePicker_waitForSetting(struct menu_live_picker *picker)
{
    FM_FocalHost_wait(1);
    Focal_work(picker, MENU_LIVE_PICKER_WAKE | FM_FOCAL_CHANGE_FRAME,
               Focalized_MenuLivePicker_settle);
    FM_FocalHost_schedule();
    return 1;
}

static void Focalized_MenuLivePicker_refocus(struct menu_live_picker *picker, int index)
{
    Focal_focus(0, 0);
    picker->focus.index = (uint32_t)index;
    ++picker->focus.serial;
    Focal_relayout(picker);
}

/* The action lists other options now: the wheel stays on the option it was
 * on, or on the nearest place left when the action no longer has it. */
static void Focalized_MenuLivePicker_relist(struct menu_live_picker *picker)
{
    struct FM_Action action;
    int index;
    picker->held_key = FM_ACTION_NONE;
    picker->held = -1;
    if (FM_Action_get(picker->action, &action) != FM_Result_DONE || action.count <= 0) return;
    expand_variants(picker, &action);
    index = Focalized_MenuLivePicker_place(picker, action.count, picker->key);
    if (index < 0) index = picker->index < action.count ? picker->index : action.count - 1;
    (void)Focalized_MenuLivePicker_focus(picker, (unsigned int)index);
    if (!picker->shift_open && !picker->temperature.choices)
        Focalized_MenuLivePicker_refocus(picker, index);
}

static int Focalized_MenuLivePicker_settleTemperature(struct menu_live_picker *picker)
{
    const struct fujimod_action *choices = picker->temperature.choices;
    if (!choices || picker->shift_open) return 0;
    const uint32_t key = action_key(choices, picker->temperature_index);
    if (key != action_current(choices)) {
        (void)picker->temperature.apply(key);
        return Focalized_MenuLivePicker_waitForSetting(picker);
    }
    const enum temperature_exit exit = picker->temperature_exit;
    if (!exit && !picker->accepting) return 0;
    if (!picker->temperature.commit())
        return Focalized_MenuLivePicker_waitForSetting(picker);
    picker->temperature_exit = TEMPERATURE_STAY;
    if (exit == TEMPERATURE_SHIFT) {
        Focalized_MenuLivePicker_beginShift(picker);
    } else if (exit == TEMPERATURE_BACK) {
        picker->temperature.choices = 0;
        Focalized_MenuLivePicker_refocus(picker, picker->index);
    }
    return 0;
}

static int Focalized_MenuLivePicker_commit(struct menu_live_picker *picker)
{
    if (picker->applied) return 1;
    /* The action has ended or lists other options than the wheel shows: list
     * those, and write nothing until one of them is accepted. */
    if (!FM_Action_isCurrent(&picker->reading)) {
        picker->accepting = 0;
        picker->read_at = FM_Menu_revision() - 1u;
        Focal_relayout(picker);
        return 0;
    }
    if (picker->wanted == FM_ACTION_NONE ||
        show_choice(picker, picker->wanted, 1) != FM_Result_DONE) return 0;
    picker->applied = 1;
    Focalized_MenuObservation_applied(picker->row, picker->action, picker->wanted);
    return 1;
}

/* Bring the camera to what the picker asks for: the focused option's
 * preview, the grid's values, then the apply OK asked for. Nonzero while
 * the camera has not taken all of it. */
static int Focalized_MenuLivePicker_settle(void *state)
{
    struct menu_live_picker *picker = state;
    if (picker->applied) return 0;
    /* Ending the preview gives back everything changed since it began, so
     * it begins before the grid moves. An apply needs no preview first.
     * The provider keeps the newest option asked for, so one request per
     * focused option is enough; a change event whose action is idle but
     * shows another option asks once more. */
    if (!picker->accepting && picker->body->interaction != FOCALIZED_SHORTCUT_CONFIRM &&
        !picker->body->preview_underlay) {
        struct FM_Action action;
        int idle_mismatch = FM_Action_get(picker->action, &action) == FM_Result_DONE &&
            picker->wanted != FM_ACTION_NONE && !action.busy &&
            action.current != native_key(picker, picker->wanted);
        if (picker->shown != picker->wanted || idle_mismatch) {
            if (show_choice(picker, picker->wanted, 0) != FM_Result_DONE)
                return 1;
            picker->shown = picker->wanted;
        }
    }
    if (Focalized_MenuLivePicker_settleTemperature(picker)) return 1;
    if (!picker->shift_open && picker->body->editor_opens_shift &&
        picker->body->editor_opens_shift()) {
        Focalized_MenuLivePicker_beginShift(picker);
        return 1;
    }
    if (picker->shift_owed) {
        const struct Focal_ShiftGrid *grid = picker->body->shift;
        int held[2];
        grid->read(held);
        if (held[0] != picker->values[0] || held[1] != picker->values[1]) {
            /* The grid takes one axis a call: the next frame asks for the
             * rest, and for one the camera refused again. Its change
             * finishes on stock's own task, so give it a turn first. */
            (void)grid->apply(picker->values);
            return Focalized_MenuLivePicker_waitForSetting(picker);
        }
        picker->shift_owed = 0;
    }
    /* BACK keeps the grid up until stock holds the values it opened with:
     * the wheel shows again on its option, still previewed. */
    if (picker->shift_closing) {
        picker->shift_closing = 0;
        picker->shift_open = 0;
        if (picker->body->editor_resume) picker->body->editor_resume();
        Focalized_MenuLivePicker_refocus(picker, picker->temperature.choices ?
            picker->temperature_index : picker->index);
        return 1;
    }
    /* An option a screen stock draws goes there over an ended preview: only
     * that screen sets the choice, as stock's picker does. */
    if (picker->handing_off) {
        if (picker->shown != FM_ACTION_NONE) return 1;
        if (!picker->body->hand_off || !picker->body->hand_off(picker->row, picker->key)) {
            picker->handing_off = 0;
            picker->wanted = picker->key;
            Focalized_MenuLivePicker_request(picker);
            return 1;
        }
        picker->handing_off = 0;
        picker->handed = 1;
        return 0;
    }
    if (!picker->accepting) return 0;
    /* An apply keeps the grid's values with its option, so it follows them. */
    struct FM_ActionOption option;
    const FM_MenuId child = picker->body->interaction != FOCALIZED_LIVE_DETAIL &&
        wheel_option(picker, picker->index, &option) == FM_Result_DONE ? option.opens : 0;
    if (!Focalized_MenuLivePicker_commit(picker)) return picker->accepting;
    if (child) Focalized_MenuStack_requestOpen(child);
    else Focalized_MenuStack_requestBack();
    return 0;
}

/* Ask at once, and again on each wake while the camera refuses. */
static void Focalized_MenuLivePicker_request(struct menu_live_picker *picker)
{
    if (Focalized_MenuLivePicker_settle(picker))
        Focal_work(picker, MENU_LIVE_PICKER_WAKE, Focalized_MenuLivePicker_settle);
}

/* ---- Leaving --------------------------------------------------------- */

/* Apply the focused option. The picker leaves once the action has taken
 * it. */
static void Focalized_MenuLivePicker_apply(struct menu_live_picker *picker)
{
    if (picker->wanted == FM_ACTION_NONE) return;
    picker->accepting = 1;
    Focalized_MenuLivePicker_request(picker);
}

/* OK on an option that opens a screen stock draws hands it that screen
 * instead, over an ended preview: only that screen chooses it, as stock's
 * picker does. */
static void Focalized_MenuLivePicker_handOff(struct menu_live_picker *picker)
{
    picker->handing_off = 1;
    picker->wanted = FM_ACTION_NONE;
    picker->accepting = 0;
    Focalized_MenuLivePicker_request(picker);
    Focal_relayout(picker);
}

/* BACK ends the preview and leaves, or keeps the choice stock's BACK keeps.
 * BACK also leaves an apply the camera keeps refusing, without it. Where
 * BACK keeps the choice, the option the picker opened on, its grid and
 * temperature never opened, is no choice: nothing is written. */
static void Focalized_MenuLivePicker_back(void *context)
{
    struct menu_live_picker *picker = context;
    if (picker->temperature.choices) {
        picker->temperature_exit = TEMPERATURE_BACK;
        picker->accepting = 0;
        Focalized_MenuLivePicker_request(picker);
        return;
    }
    if (picker->body->accept_on_back && !picker->accepting &&
        picker->wanted != FM_ACTION_NONE &&
        (picker->wanted != picker->opening_key || picker->detailed)) {
        Focalized_MenuLivePicker_apply(picker);
        return;
    }
    picker->accepting = 0;
    picker->wanted = FM_ACTION_NONE;
    Focalized_MenuLivePicker_request(picker);
    Focalized_MenuStack_requestBack();
}

/* A picker that goes without an apply ends the preview it left running. */
static void Focalized_MenuLivePicker_cleanup(void *state)
{
    const struct menu_live_picker *picker = state;
    if (!picker->applied && !picker->handed && picker->shown != FM_ACTION_NONE)
        (void)show_choice(picker, FM_ACTION_NONE, 0);
}

/* ---- The shift grid -------------------------------------------------- */

/* The grid opens from a focused option that has one, over that option's
 * preview; 1 when it opened. */
static void Focalized_MenuLivePicker_beginShift(struct menu_live_picker *picker)
{
    const struct Focal_ShiftGrid *grid = picker->body->shift;
    grid->read(picker->opening);
    picker->detailed = 1;
    picker->values[0] = picker->opening[0];
    picker->values[1] = picker->opening[1];
    picker->shift_open = 1;
    picker->accepting = 0;
    Focal_focus(picker->row, picker->row);
    Focal_relayout(picker);
}

static int Focalized_MenuLivePicker_openDetail(struct menu_live_picker *picker)
{
    struct Focal_PickerOption option = {0};
    if (picker->shift_open || picker->wanted == FM_ACTION_NONE) return 0;
    if (picker->temperature.choices) {
        picker->temperature_exit = TEMPERATURE_SHIFT;
    } else if (picker->body->temperature &&
               picker->body->temperature(picker->row, native_key(picker, picker->key), &picker->temperature)) {
        const struct fujimod_action *choices = picker->temperature.choices;
        const int current = action_index(choices, action_current(choices));
        picker->detailed = 1;
        picker->temperature_index = current < 0 ? 0 : current;
        Focalized_MenuLivePicker_refocus(picker, picker->temperature_index);
    } else {
        if (!picker->body->shift) return 0;
        picker->body->option(picker->row, native_key(picker, picker->key), &option);
        if (!option.opens) return 0;
        Focalized_MenuLivePicker_beginShift(picker);
    }
    Focalized_MenuLivePicker_request(picker);
    return 1;
}

/* BACK from the grid gives back the values it opened with, over the same
 * preview: the option stays previewed, as stock's WBFINE keeps it. */
static void Focalized_MenuLivePicker_closeShift(struct menu_live_picker *picker)
{
    if (picker->shift_closing) return;
    picker->values[0] = picker->opening[0];
    picker->values[1] = picker->opening[1];
    picker->shift_owed = 1;
    picker->shift_closing = 1;
    picker->accepting = 0;
    Focalized_MenuLivePicker_request(picker);
    Focal_relayout(picker);
}

static void Focalized_MenuLivePicker_moveShift(struct menu_live_picker *picker,
                                                unsigned int direction)
{
    if (!Focal_ShiftGrid_move(picker->body->shift, picker->values, direction)) return;
    picker->shift_owed = 1;
    Focalized_MenuLivePicker_request(picker);
    Focal_relayout(picker);
}

/* ---- The wheel ------------------------------------------------------- */

/* A wheel row shows the option's artwork or a text chip. */
static void Focalized_MenuLivePicker_visualAt(const void *context, uint32_t index,
                                               struct Focal_PickerOption *out)
{
    const struct menu_live_picker *picker = context;
    const struct Focalized_MenuLivePickerBody *body = picker->body;
    struct FM_ActionOption option;
    if (picker->temperature.choices) {
        picker->temperature.option(&picker->temperature,
            action_key(picker->temperature.choices, index), out);
        return;
    }
    if (wheel_option(picker, (int)index, &option) != FM_Result_DONE) return;
    if (picker->variants != FM_ACTION_NONE && variant_key(option.key)) {
        variant_artwork(body->variants, option.key, out);
    } else if (body->choice) body->choice(picker->row, &option, out);
    else if (body->visual) body->visual(picker->row, option.key, out);
    else if (body->option) body->option(picker->row, option.key, out);
    else {
        Focal_textSet(&out->name, option.caption.utf8);
        out->text_chip = 1;
        out->fit_text_chip = 1;
    }
}

static uint32_t Focalized_MenuLivePicker_keyAt(const void *context, uint32_t index)
{
    const struct menu_live_picker *picker = context;
    struct FM_ActionOption option;
    if (picker->temperature.choices) return action_key(picker->temperature.choices, index);
    return wheel_option(picker, (int)index, &option) == FM_Result_DONE ?
        option.key : FM_ACTION_NONE;
}

/* The whole option, with the card's name and description. */
static void Focalized_MenuLivePicker_optionAt(const void *context, uint32_t index,
                                               struct Focal_PickerOption *out)
{
    const struct menu_live_picker *picker = context;
    if (picker->temperature.choices || !picker->body->option) {
        Focalized_MenuLivePicker_visualAt(picker, index, out);
        return;
    }
    const uint32_t key = Focalized_MenuLivePicker_keyAt(picker, index);
    if (key != FM_ACTION_NONE) picker->body->option(picker->row, native_key(picker, key), out);
}

static int Focalized_MenuLivePicker_allowedAt(const void *context, uint32_t index)
{
    const struct menu_live_picker *picker = context;
    struct FM_ActionOption option;
    if (picker->temperature.choices)
        return action_allowed(picker->temperature.choices, action_key(picker->temperature.choices, index));
    return wheel_option(picker, (int)index, &option) == FM_Result_DONE &&
        option.allowed;
}

static const struct Focal_LivePickerSource Focalized_MenuLivePicker_source = {
    .option = Focalized_MenuLivePicker_optionAt,
    .visual = Focalized_MenuLivePicker_visualAt,
    .key = Focalized_MenuLivePicker_keyAt,
    .allowed = Focalized_MenuLivePicker_allowedAt,
};

/* Focus moved to another option: the live image follows it. */
static void Focalized_MenuLivePicker_focused(void *context, unsigned int index)
{
    struct menu_live_picker *picker = context;
    if (picker->temperature.choices) {
        if (picker->temperature_exit || picker->accepting || picker->temperature_index == (int)index)
            return;
        picker->temperature_index = (int)index;
        Focalized_MenuLivePicker_request(picker);
        Focal_relayout(picker);
        return;
    }
    if ((int)index == picker->index || !Focalized_MenuLivePicker_focus(picker, index))
        return;
    picker->accepting = 0;
    picker->handed = 0;
    Focalized_MenuLivePicker_request(picker);
    Focal_relayout(picker);
}

static int Focalized_MenuLivePicker_openEditor(struct menu_live_picker *picker)
{
    if (!picker->body->open_editor || !picker->body->open_editor(native_key(picker, picker->key))) return 0;
    /* The wheel is rebuilt when the editor closes. Restore its active row. */
    picker->focus.index = (uint32_t)picker->index;
    ++picker->focus.serial;
    Focal_relayout(picker);
    return 1;
}

/* OK opens the grid from an option that has one, where OK then applies it,
 * hands an option stock draws to its screen, and applies any other. */
static void Focalized_MenuLivePicker_selected(void *context, unsigned int index)
{
    struct menu_live_picker *picker = context;
    if (picker->temperature.choices) {
        picker->temperature_index = (int)index;
        (void)Focalized_MenuLivePicker_openDetail(picker);
        return;
    }
    if (!Focalized_MenuLivePicker_focus(picker, index)) return;
    if (Focalized_MenuLivePicker_openEditor(picker)) return;
    if (picker->body->hands_off && picker->body->hands_off(picker->row, native_key(picker, picker->key))) {
        Focalized_MenuLivePicker_handOff(picker);
        return;
    }
    if (!Focalized_MenuLivePicker_openDetail(picker))
        Focalized_MenuLivePicker_apply(picker);
}

static void Focalized_MenuLivePicker_opened(void *context, unsigned int index)
{
    struct menu_live_picker *picker = context;
    if (picker->body->interaction != FOCALIZED_LIVE_DETAIL) Focalized_MenuLivePicker_selected(picker, index);
    else if (picker->temperature.choices || Focalized_MenuLivePicker_focus(picker, index))
        (void)Focalized_MenuLivePicker_openDetail(picker);
}

/* The footer's hints, tapped: the first accepts on the wheel and on the
 * grid, and the wheel's second opens the grid. */
static void Focalized_MenuLivePicker_hintSelected(void *context, unsigned int index)
{
    struct menu_live_picker *picker = context;
    if (index == 0) Focalized_MenuLivePicker_apply(picker);
    else if (index == 1) (void)Focalized_MenuLivePicker_openDetail(picker);
}

static const struct Focal_LivePickerDelegate Focalized_MenuLivePicker_delegate = {
    .focused = Focalized_MenuLivePicker_focused,
    .selected = Focalized_MenuLivePicker_selected,
    .hint_selected = Focalized_MenuLivePicker_hintSelected,
    .opened = Focalized_MenuLivePicker_opened,
    .back = Focalized_MenuLivePicker_back,
};

static const struct Focal_KeyActionRowDelegate Focalized_MenuLivePicker_shiftHints = {
    .selected = Focalized_MenuLivePicker_hintSelected,
};

/* The keys the page takes itself: BACK, LEFT to accept and RIGHT to the
 * grid on the wheel, which handles the rest along the focus chain, and
 * every key of the grid. */
static int Focalized_MenuLivePicker_respond(void *context, uint16_t layer,
                                             const struct Focal_Event *event)
{
    struct menu_live_picker *picker = context;
    (void)layer;
    if (picker->shift_open) {
        /* BACK keeps the grid up until stock has its values back: nothing
         * else it takes acts while that is owed. */
        if (picker->shift_closing) return 1;
        switch (event->kind) {
        case FOCAL_BACK:
            Focalized_MenuLivePicker_closeShift(picker);
            return 1;
        case FOCAL_ACTIVATE:
            Focalized_MenuLivePicker_apply(picker);
            return 1;
        case FOCAL_MOVE:
            Focalized_MenuLivePicker_moveShift(picker, event->direction);
            return 1;
        case FOCAL_ADJUST:
            /* The dials move nothing on the grid, nor on the menu under it. */
            return 1;
        default:
            return 0;
        }
    }
    if (event->kind == FOCAL_BACK) {
        Focalized_MenuLivePicker_back(picker);
        return 1;
    }
    if (picker->body->interaction != FOCALIZED_LIVE_DETAIL &&
        event->kind == FOCAL_KEY && event->key == FOCALIZED_KEY_CAPTURE) {
        /* S1 accepts the setting and continues to stock without opening a child. */
        (void)Focalized_MenuLivePicker_commit(picker);
        return 0;
    }
    if (event->kind != FOCAL_MOVE) return 0;
    if (picker->body->rail && (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT)) {
        picker->body->rail->adjust(picker->key, event->direction == FOCAL_RIGHT ? 1 : -1);
        /* The same mode can now carry a different staged action key. */
        (void)Focalized_MenuLivePicker_focus(picker, (unsigned int)picker->index);
        Focal_relayout(picker);
        return 1;
    }
    if (picker->body->interaction != FOCALIZED_LIVE_DETAIL && event->direction == FOCAL_RIGHT) {
        struct FM_ActionOption option;
        if (wheel_option(picker, picker->index, &option) == FM_Result_DONE && option.opens)
            Focalized_MenuLivePicker_apply(picker);
        return 1;
    }
    if (event->direction == FOCAL_LEFT) {
        Focalized_MenuLivePicker_apply(picker);
        return 1;
    }
    return event->direction == FOCAL_RIGHT && Focalized_MenuLivePicker_openDetail(picker);
}

/* ---- Drawing --------------------------------------------------------- */

/* The picker suppresses stock's shooting display. What that display would
 * show for the previewed value (a framing guide) is asked of the features
 * that draw it, and drawn over the live image under the picker. */
/* Stroke room for FM_StockDisplayPreview, from this pass's memory. */
static struct FM_StockDisplayStroke *Focalized_MenuLivePicker_strokes(void *context)
{
    _Static_assert(sizeof(struct FM_StockDisplayStroke) == sizeof(struct Focal_Stroke) &&
                   FM_STOCK_DISPLAY_PREVIEW_SUBPIXEL == FOCAL_STROKE_SUBPIXEL, "stroke layout");
    struct Focal_StrokeList **list = context;
    *list = Focal_StrokeList_reserve(FM_STOCK_DISPLAY_PREVIEW_STROKES);
    return *list ? (struct FM_StockDisplayStroke *)(*list)->stroke : 0;
}

/* What stock's shooting display would show for the previewed value, which
 * the GL display hides while this screen is up: under the controls. */
static void Focalized_MenuLivePicker_overlay(void)
{
    struct Focal_StrokeList *list = 0;
    struct FM_StockDisplayShapes shapes = {
        .reserve = Focalized_MenuLivePicker_strokes, .context = &list,
    };
    const Clay_Dimensions size = Focal_screenSize();
    FM_StockDisplayPreview_emit(&(struct FM_StockDisplayPreview){
        (unsigned int)size.width, (unsigned int)size.height, &shapes});
    for (unsigned int i = 0; i < shapes.boxes; ++i) {
        const struct FM_StockDisplayBox *box = &shapes.box[i];
        CLAY(FOCAL_IDI("live-view-box", i), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(box->width), CLAY_SIZING_FIXED(box->height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = -1,
                         .offset = {(float)box->x, (float)box->y}},
            .backgroundColor = {box->rgba & 0xffu, box->rgba >> 8 & 0xffu,
                                box->rgba >> 16 & 0xffu, box->rgba >> 24},
        }) {}
    }
    if (!list) return;
    list->color = (Clay_Color){shapes.stroke_rgba & 0xffu, shapes.stroke_rgba >> 8 & 0xffu,
                               shapes.stroke_rgba >> 16 & 0xffu, shapes.stroke_rgba >> 24};
    list->count = shapes.strokes;
    Focal_Strokes(FOCAL_ID("live-view-strokes"), list, size.width, size.height, -1);
}

static void Focalized_MenuLivePicker_shiftScreen(struct menu_live_picker *picker,
                                                 const struct Focal_ShiftGrid *grid,
                                                 const struct Focal_PickerOption *entry,
                                                 const struct Focal_Text *title)
{
    struct Focal_ShiftGridProps props = {
        .content = {
            .hint = {FOCAL_FOOTER_GLYPH_INLINE, grid->set_hint, 0},
            .artwork = grid->artwork,
            .values = {picker->values[0], picker->values[1]},
            .minimum = grid->minimum, .maximum = grid->maximum,
        },
        .delegate = &Focalized_MenuLivePicker_shiftHints,
        .context = picker,
    };
    Focal_textSet(&props.content.title.label, title->utf8);
    props.content.mode_artwork = (struct Focal_TitleArtwork){
        .id = entry->artwork, .width = entry->artwork_width,
        .height = entry->artwork_height};
    if (grid->format) grid->format(picker->values, &props.content.caption);
    Focal_ShiftGrid(props);
}

static void Focalized_MenuLivePicker_wheel(struct menu_live_picker *picker, int count, int current,
                                           const struct Focal_PickerOption *entry,
                                           const struct Focal_Text *title, uint32_t id)
{
    const struct Focalized_MenuLivePickerBody *body = picker->body;
    const struct Focal_FooterHint hints[2] = {
        {FOCAL_FOOTER_GLYPH_INLINE, body->hints[0], 0},
        {FOCAL_FOOTER_GLYPH_INLINE, body->hints[1], 0},
    };
    struct Focal_RailChoices choices = {0};
    if (body->rail) body->rail->choices(picker->key, &choices);
    FOCAL_LIVE_PICKER(
        .rail = body->rail ? &choices : 0,
        .id = id,
        .source = &Focalized_MenuLivePicker_source,
        .delegate = &Focalized_MenuLivePicker_delegate,
        .context = picker, .count = (unsigned int)count,
        .current = body->focus_marker_only ? -1 : current,
        /* A change between WB and Kelvin recenters the strip. Let only a
         * completed pan choose a different row during that layout change. */
        .recessed = body->temperature != 0,
        .focus = picker->focus, .title = *title,
        .name = entry->name, .description = entry->description,
        .hints = hints, .hint_count = body->hints[0] || body->hints[1] ? 2u : 0u,
        .opens = entry->opens, .accent = FOCAL_ACCENT_RED,
        .text_preview = entry->text_preview, .marks = body->marks,
        .opened_on = picker->temperature.choices ? -1 : picker->opened_on,
        .box = entry->box,
    );
}

/* Tell tools what the picker shows. The wheel's window and viewport belong
 * to the toolkit, so they are read after its layout; the grid shows none. */
static void Focalized_MenuLivePicker_publish(struct menu_live_picker *picker, int count, int current,
                                             const struct Focal_ShiftGrid *grid,
                                             const struct Focal_Text *title,
                                             const struct Focal_PickerOption *entry, uint32_t id)
{
    struct Focal_LazyRows rows = {0};
    struct Focal_ScrollMetrics metrics;
    int first = 0, visible = 0;
    float left = 0.0f, width = 0.0f, top = 0.0f, scroll = 0.0f;
    if (picker->shift_open && grid) {
        /* The grid's rows show the values stock holds, as the camera's own
         * editor reads them, not the ones a press has asked for. */
        int values[2];
        grid->read(values);
        Focalized_MenuObservation_liveGrid(picker->row, count, picker->index,
            picker->key, picker->held, values, title, grid->axis_labels);
        return;
    }
    const int temperature = picker->temperature.choices != 0;
    const int index = temperature ? picker->temperature_index : picker->index;
    const uint32_t key = Focalized_MenuLivePicker_keyAt(picker, index);
    const uint32_t current_key = current < 0 ? FM_ACTION_NONE :
        Focalized_MenuLivePicker_keyAt(picker, current);
    /* The wheel's options follow the current menu tree and active list. */
    const uint32_t revision = FM_Menu_revision() ^ (current_key * 16777619u) ^
        ((uint32_t)temperature << 31);
    if (Focalized_MenuObservation_optionsKept(FOCALIZED_MENU_OPTIONS_LIVE, picker->row, revision)) {
        Focalized_MenuObservation_optionFocus(key, index);
    } else {
        Focalized_MenuObservation_beginOptions(FOCALIZED_MENU_OPTIONS_LIVE, picker->row,
            temperature ? FM_ACTION_NONE : picker->action, current_key);
        for (int i = 0; i < count; ++i)
            Focalized_MenuObservation_option(Focalized_MenuLivePicker_keyAt(picker, i),
                Focalized_MenuLivePicker_allowedAt(picker, i));
        Focalized_MenuObservation_endOptions(key, count, index);
        Focalized_MenuObservation_keepOptions(revision);
    }
    if (Focal_LivePicker_rows(id, &rows)) {
        first = (int)rows.resting_first;
        visible = (int)(rows.resting_end - rows.resting_first);
    }
    Focal_LivePicker_scrollMetrics(id, &metrics);
    left = metrics.viewport.x;
    width = metrics.viewport.width;
    top = metrics.viewport.y;
    scroll = metrics.offset;
    Focalized_MenuObservation_liveWheel(picker->row, count, index,
        key, current, first, visible, left, width, top, scroll,
        title, &entry->name);
}

static void custom_wb_button(void *context, unsigned int index)
{
    struct menu_live_picker *picker = context;
    const enum Focalized_CustomWbView state = Focalized_customWbView();
    if (index == 1 && state == FOCALIZED_CWB_MEASURE && picker->body->shift) {
        picker->custom_shift_requested = 1;
        Focalized_customWbAnswer(0);
    } else {
        Focalized_customWbAnswer(index == 1);
    }
}

static int custom_wb_input(void *context, uint16_t layer, const struct Focal_Event *event)
{
    (void)layer;
    if (event->kind == FOCAL_BACK) custom_wb_button(context, 0);
    if (event->kind == FOCAL_ACTIVATE) custom_wb_button(context, 1);
    /* The camera's shutter is still the measurement input. */
    return event->kind != FOCAL_KEY || event->key != FOCALIZED_KEY_CAPTURE ||
        Focalized_customWbView() != FOCALIZED_CWB_MEASURE;
}

static void custom_wb_screen(Clay_ElementId screen, enum Focalized_CustomWbView state,
                             struct menu_live_picker *picker)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_Dimensions size = Focal_screenSize();
    const char *title = "CUSTOM WHITE BALANCE";
    const char *message = "Preparing white balance";
    const int warning = Focalized_customWbExposureWarning(state);
    if (state == FOCALIZED_CWB_RESULT) message = "Measurement ready";
    if (state == FOCALIZED_CWB_MEASURE) message = "Aim at a neutral target and press the shutter";
    if (state == FOCALIZED_CWB_OVER) message = "Target is too bright";
    if (state == FOCALIZED_CWB_UNDER) message = "Target is too dark";
    static const struct Focal_KeyActionRowDelegate delegate = {.selected = custom_wb_button};
    const struct Focal_FooterHint hints[] = {
        {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL,
         .text = state == FOCALIZED_CWB_RESULT ? "RETRY" : "CANCEL"},
        {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM,
         .text = state == FOCALIZED_CWB_RESULT ? "SET" : warning ? "RETRY" : "SHIFT"},
    };
    struct Focal_Row header = {0};
    Focal_textSet(&header.label, title);
    FOCAL_LAYER(screen,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .interactive = true) {
        FOCAL_FULL_PAGE_TITLE(.title = &header, .appearance = FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
        if (state == FOCALIZED_CWB_MEASURE) {
            /* Match the centered framing guide for Fuji's measurement. */
            CLAY(FOCAL_ID("target"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(size.width / 2),
                                       CLAY_SIZING_FIXED(size.height / 2)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {.parent = CLAY_ATTACH_POINT_CENTER_CENTER,
                                     .element = CLAY_ATTACH_POINT_CENTER_CENTER}},
                .border = {.color = theme->text, .width = CLAY_BORDER_ALL(1)},
            }) {}
        }
        CLAY(FOCAL_ID("measurement"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        }) {}
        CLAY(FOCAL_ID("instruction-area"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {.bottom = theme->key_action.height + theme->key_action.bottom + 9},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
        }) {
            CLAY(FOCAL_ID("instruction"), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                           .padding = {10, 10, 4, 4}},
                .backgroundColor = theme->group.page,
            }) {
                CLAY_TEXT(Focal_text(message, (unsigned int)strlen(message)),
                          CLAY_TEXT_CONFIG({.fontSize = 18, .textColor = theme->text}));
            }
        }
        const int second = state == FOCALIZED_CWB_RESULT || warning ||
            (state == FOCALIZED_CWB_MEASURE && picker->body->shift);
        FOCAL_KEY_ACTION_ROW(.hints = hints, .count = second ? 2 : 1,
                             .placement = FOCAL_KEY_ACTION_BAR, .anchor = screen.id,
                             .delegate = &delegate, .context = picker);
    }
    Focal_own(screen.id, custom_wb_input, 0, 0, picker);
    Focal_focus(screen.id, 0);
    Focalized_MenuObservation_title(title);
    Focalized_MenuObservation_focusedText(message, "");
}

void MenuLivePicker(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(MenuLivePicker) {
        struct menu_live_picker *picker = FOCAL_STATE(struct menu_live_picker);
        struct FM_Action action;
        if (!picker || !view) return;
        const Clay_ElementId screen = {.id = view->id};
        const enum Focalized_CustomWbView calibration = Focalized_customWbView ?
            Focalized_customWbView() : FOCALIZED_CWB_NONE;
        if (calibration != FOCALIZED_CWB_NONE) {
            picker->calibrating = 1;
            custom_wb_screen(screen, calibration, picker);
            return;
        }
        if (picker->calibrating) {
            picker->calibrating = 0;
            if (picker->custom_shift_requested) {
                picker->custom_shift_requested = 0;
                picker->wanted = picker->key;
                Focalized_MenuLivePicker_beginShift(picker);
            } else {
                Focalized_MenuLivePicker_refocus(picker, picker->index);
            }
        }
        if (!picker->opened) {
            struct FM_MenuNode node;
            picker->opened = 1;
            picker->row = view->id;
            picker->body = Focalized_menuLivePicker(view->id);
            if (!picker->body ||
                FM_Menu_getNode(view->id, &node) != FM_Result_DONE ||
                FM_Action_get(node.action, &action) != FM_Result_DONE) {
                picker->body = 0;
                Focalized_MenuStack_requestBack();
                return;
            }
            picker->action = node.action;
            picker->reading = FM_Action_reading(node.action);
            picker->read_at = FM_Menu_revision();
            picker->wanted = picker->shown = FM_ACTION_NONE;
            picker->variants = FM_ACTION_NONE;
            if (picker->body->variants) {
                struct FM_ActionOption first;
                struct FM_Action variants;
                FM_ActionId id = FM_Action_find(picker->body->variants->action);
                if (FM_Action_get(id, &variants) == FM_Result_DONE && variants.enabled &&
                    variants.count == 3 && FM_Action_getOption(node.action, 0, &first) == FM_Result_DONE &&
                    first.key == 0) picker->variants = id;
            }
            expand_variants(picker, &action);
            /* It opens on the option the action holds. */
            picker->held_key = picker->opening_key = action.current;
            picker->held = picker->opened_on =
                Focalized_MenuLivePicker_place(picker, action.count, action.current);
            (void)Focalized_MenuLivePicker_focus(picker,
                picker->held < 0 ? 0u : (unsigned int)picker->held);
            picker->focus = (struct Focal_FocusRequest){
                .index = (uint32_t)picker->index, .serial = 1};
            Focal_onCleanup(picker, Focalized_MenuLivePicker_cleanup);
        }
        if (!picker->body || FM_Action_get(picker->action, &action) != FM_Result_DONE)
            return;
        /* Reading a computed list costs its every option, and the wheel is
         * laid out for each move: read it again when the menu changed. */
        const FM_MenuRevision revision = FM_Menu_revision();
        if (picker->read_at != revision) {
            const struct FM_ActionReading before = picker->reading;
            picker->reading = FM_Action_reading(picker->action);
            picker->read_at = revision;
            if (picker->reading.revision != before.revision ||
                picker->reading.instance != before.instance)
                Focalized_MenuLivePicker_relist(picker);
        }
        expand_variants(picker, &action);
        /* A preview that lands moves the option the action holds, most
         * often to the focused one: only another is looked up. */
        if (action.current != picker->held_key) {
            picker->held_key = action.current;
            picker->held = action.current == picker->key ? picker->index :
                Focalized_MenuLivePicker_place(picker, action.count, action.current);
        }
        /* The change event reports an action that is idle but shows another
         * option than the focused one: ask once more for what it shows. */
        if (!picker->body->preview_underlay && !picker->accepting && !action.busy &&
            picker->shown == picker->wanted &&
            picker->wanted != FM_ACTION_NONE && action.current != picker->wanted)
            Focalized_MenuLivePicker_request(picker);
        const struct Focalized_MenuLivePickerBody *body = picker->body;
        const struct Focal_ShiftGrid *grid = picker->shift_open ? body->shift : 0;
        struct Focal_PickerOption entry = {0};
        struct Focal_Text title = {0};
        const unsigned int title_resource = grid ? grid->title_resource : body->title;
        if (title_resource) Focal_textSet(&title, x70_action_resource_caption(title_resource, 0));
        else if (view->node) Focal_textSet(&title, FM_MenuNode_title(view->node));
        if (picker->index < action.count) {
            if (body->option) body->option(picker->row, native_key(picker, picker->key), &entry);
            else Focalized_MenuLivePicker_visualAt(picker, (uint32_t)picker->index, &entry);
        }
        if (picker->variants != FM_ACTION_NONE && native_key(picker, picker->key) == 0) {
            struct FM_ActionOption variant;
            if (variant_key(picker->key)) variant_artwork(body->variants, picker->key, &entry);
            if (FM_Action_getOption(picker->variants, (int)variant_key(picker->key), &variant) == FM_Result_DONE) {
                Focal_textSet(&entry.name, variant.caption.utf8);
                /* Keep the camera's R/B readout alongside the explanation. */
                const char *text = variant.description.utf8;
                size_t length = text ? strlen(text) : 0;
                size_t axes = strlen(entry.description.utf8);
                if (length && length + axes + 2 <= sizeof entry.description.utf8) {
                    memmove(entry.description.utf8 + length + 1, entry.description.utf8, axes + 1);
                    memcpy(entry.description.utf8, text, length);
                    entry.description.utf8[length] = axes ? '\n' : 0;
                }
            }
        }
        if (body->editor && body->editor()) {
            picker->editing = 1;
            return;
        }
        /* The editor has closed: it may go on to the grid. */
        if (picker->editing) {
            picker->editing = 0;
            Focalized_MenuLivePicker_request(picker);
        }
        int count = action.count, current = picker->held;
        /* Keep each wheel's scroll and focus tied to its own option list. */
        uint32_t wheel = FOCAL_ID("live-picker").id;
        if (!grid && picker->temperature.choices) {
            const struct fujimod_action *choices = picker->temperature.choices;
            wheel = FOCAL_ID("temperature-picker").id;
            count = (int)action_count(choices);
            current = action_index(choices, action_current(choices));
            title = entry.name;
            picker->temperature.option(&picker->temperature,
                action_key(choices, picker->temperature_index), &entry);
        }
        FOCAL_LAYER(screen,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .interactive = true) {
            if (body->preview_underlay) body->preview_underlay(picker->key);
            Focalized_MenuLivePicker_overlay();
            if (grid) Focalized_MenuLivePicker_shiftScreen(picker, grid, &entry, &title);
            else Focalized_MenuLivePicker_wheel(picker, count, current, &entry, &title, wheel);
        }
        Focal_own(screen.id, Focalized_MenuLivePicker_respond, 0, 0, picker);
        Focalized_MenuLivePicker_publish(picker, count, current, grid, &title, &entry, wheel);
    }
}
FM_MENU_VIEW(MenuLivePicker);
