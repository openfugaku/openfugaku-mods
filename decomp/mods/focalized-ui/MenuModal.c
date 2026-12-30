/* A page's dialog and text keyboard, presented over the page on top of the
 * stack. The page's libraries own both: this reads what they have open
 * whenever it is laid out and after every input it passes them. */
#include "MenuStack.h"

#include "Confirmation.h"
#include "TextKeyboard.h"
#include "focal_components.h"
#include "focal_gesture.h"
#include "focal_ui.h"
#include "input_profile.h"
#include "menu_modal.h"
#include "menu_observation.h"

struct menu_modal {
    struct Focal_Confirmation dialog;
    struct Focal_Keyboard keyboard;
    struct Focal_FocusRequest dialog_focus;
    unsigned int dialog_kind;
    /* Each stays declared until it has moved out: its content is kept
     * after its library closed it. */
    unsigned char dialog_shown, keyboard_shown;
    unsigned char keyboard_open, answered;
};

static void Focalized_MenuModal_append(struct Focal_Text *out, const char *text)
{
    unsigned int length = 0;
    while (length + 1u < sizeof out->utf8 && out->utf8[length]) ++length;
    for (; text && *text && length + 1u < sizeof out->utf8; ++text) out->utf8[length++] = *text;
    out->utf8[length] = 0;
}

/* What tools read: the dialog, when one covers the keyboard, else the
 * keyboard. */
static void Focalized_MenuModal_publish(const struct menu_modal *state)
{
    struct Focal_Text title = {0}, text = {0};
    unsigned int line;
    if (state->dialog_kind) {
        title = state->dialog.title.label;
        for (line = 0; line < state->dialog.line_count && line < FOCAL_CONFIRMATION_LINES;
             ++line) {
            if (line) Focalized_MenuModal_append(&text, "\n");
            Focalized_MenuModal_append(&text, state->dialog.lines[line].utf8);
        }
    } else if (state->keyboard_open) {
        title = state->keyboard.title.label;
        Focalized_MenuModal_append(&text, state->keyboard.text);
    }
    Focalized_MenuObservation_modal((int)state->dialog_kind, (int)state->dialog_focus.index,
        state->keyboard_open, state->keyboard_open ? state->keyboard.focus : 0,
        &title, &text);
}

static void Focalized_MenuModal_read(struct menu_modal *state, int wait_for_layout)
{
    const unsigned int old_dialog = state->dialog_kind;
    const int was_open = old_dialog || state->keyboard_open;
    state->dialog_kind = (unsigned int)Focalized_menuModalDialog(0, 0);
    state->keyboard_open = (unsigned char)(Focalized_menuModalKeyboard(0) != 0);
    if (state->dialog_kind) {
        unsigned int focus = 0;
        (void)Focalized_menuModalDialog(&state->dialog, &focus);
        /* The dialog opens on the action its library focuses; from then
         * on focus is where the user moved it. */
        if (old_dialog != state->dialog_kind) state->dialog_focus.index = focus;
        state->dialog_shown = 1;
    }
    if (state->keyboard_open) {
        (void)Focalized_menuModalKeyboard(&state->keyboard);
        state->keyboard_shown = 1;
    }
    if (!was_open && (state->dialog_kind || state->keyboard_open)) {
        /* A touch that began on the page does not carry on into what now
         * covers it. */
        Focal_Gesture_cancel();
        if (wait_for_layout) Focal_waitForLayout();
    }
    if (old_dialog != state->dialog_kind) {
        if (!++state->dialog_focus.serial) ++state->dialog_focus.serial;
        state->answered = 0;
    }
    Focalized_MenuModal_publish(state);
}

/* The library took an input: what it has open, and the rows of the page
 * beneath, may have changed. */
static void Focalized_MenuModal_changed(struct menu_modal *state)
{
    Focalized_MenuModal_read(state, 1);
    Focalized_MenuStack_changed();
}

static void Focalized_MenuModal_tap(void *context, unsigned int key)
{
    Focalized_menuModalKeyboardDelegate.tap(0, key);
    Focalized_MenuModal_changed(context);
}

static int Focalized_MenuModal_hold(void *context, unsigned int key)
{
    const int taken = Focalized_menuModalKeyboardDelegate.hold(0, key);
    Focalized_MenuModal_changed(context);
    return taken;
}

static void Focalized_MenuModal_choose(void *context, unsigned int alternative)
{
    Focalized_menuModalKeyboardDelegate.choose(0, alternative);
    Focalized_MenuModal_changed(context);
}

static void Focalized_MenuModal_release(void *context, int type)
{
    Focalized_menuModalKeyboardDelegate.release(0, type);
    Focalized_MenuModal_changed(context);
}

static void Focalized_MenuModal_button(void *context, unsigned int button)
{
    Focalized_menuModalKeyboardDelegate.button(0, button);
    Focalized_MenuModal_changed(context);
}

static void Focalized_MenuModal_place(void *context, unsigned int cursor)
{
    Focalized_menuModalKeyboardDelegate.place(0, cursor);
    Focalized_MenuModal_changed(context);
}

static const struct Focal_KeyboardDelegate Focalized_menuModalKeys = {
    .tap = Focalized_MenuModal_tap, .hold = Focalized_MenuModal_hold,
    .choose = Focalized_MenuModal_choose, .release = Focalized_MenuModal_release,
    .button = Focalized_MenuModal_button, .place = Focalized_MenuModal_place,
};

static void Focalized_MenuModal_keyboardDismissed(void *context)
{
    struct menu_modal *state = context;
    state->keyboard_shown = state->keyboard_open;
    Focal_relayout(state);
}

static void Focalized_MenuModal_focused(void *context, unsigned int index)
{
    struct menu_modal *state = context;
    state->dialog_focus.index = index;
    Focalized_MenuModal_publish(state);
}

static void Focalized_MenuModal_answered(void *context, int accepted, int dismissed)
{
    struct menu_modal *state = context;
    if (state->answered || !state->dialog_kind || state->dialog.stays) return;
    state->answered = 1;
    Focalized_menuModalAnswer(accepted ? 0u : dismissed ? FOCALIZED_MENU_MODAL_DISMISSED : 1u);
    Focalized_MenuModal_changed(state);
}

static void Focalized_MenuModal_dialogMovedOut(void *context)
{
    struct menu_modal *state = context;
    state->dialog_shown = (unsigned char)(state->dialog_kind != 0);
    Focal_relayout(state);
}

static const struct Focal_ConfirmationDelegate Focalized_menuModalDialogDelegate = {
    .focused = Focalized_MenuModal_focused,
    .answered = Focalized_MenuModal_answered,
    .moved_out = Focalized_MenuModal_dialogMovedOut,
};

void MenuModal(struct MenuModalProps props)
{
    FOCAL_COMPONENT(MenuModal) {
        struct menu_modal *state = FOCAL_STATE(struct menu_modal);
        if (!state) return;
        Focalized_MenuModal_read(state, 0);
        if (state->keyboard_shown)
            FOCAL_TEXT_KEYBOARD(
                .id = FOCAL_ID("keyboard").id,
                .keyboard = &state->keyboard, .delegate = &Focalized_menuModalKeys,
                .context = state, .presented = state->keyboard_open,
                .accent = props.accent,
                .on_dismissed = Focalized_MenuModal_keyboardDismissed,
                .hold_key = state->keyboard.over_picture ? 0 : FOCALIZED_KEY_QUICK_MENU,
                .delete_key = state->keyboard.over_picture ? 0 : FOCALIZED_KEY_DELETE);
        if (state->dialog_shown)
            FOCAL_CONFIRMATION(
                .id = FOCAL_ID("dialog").id,
                .dialog = &state->dialog, .delegate = &Focalized_menuModalDialogDelegate,
                .context = state,
                .focus = {.index = state->dialog_focus.index,
                          .serial = state->dialog_focus.serial},
                .anchor = props.anchor, .underneath = props.underneath,
                /* A review summary drops the anchor; center it on the screen. */
                .attach_to_root = state->dialog.body != 0,
                .presented = (unsigned char)(state->dialog_kind && !state->answered),
                .single = (unsigned char)(state->dialog_kind == FOCALIZED_PAGE_DIALOG_NOTICE ||
                                          state->dialog_kind == FOCALIZED_PAGE_DIALOG_ALERT),
                .plain = (unsigned char)(state->dialog_kind == FOCALIZED_PAGE_DIALOG_ALERT),
                .accent = props.accent);
    }
}
