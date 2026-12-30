#include "focal_text_entry.h"

#include "fm_text_entry.h"
#include <string.h>

static void copy(char *out, unsigned int capacity, const char *text)
{
    unsigned int i = 0;
    for (; text && text[i] && i + 1u < capacity; ++i) out[i] = text[i];
    out[i] = 0;
}

static int describe(struct Focal_TextEntryOverlay *overlay)
{
    static const unsigned char kinds[] = {
        [FM_TEXT_ENTRY_KEY_CHARACTER] = FOCAL_KEYBOARD_CHARACTER,
        [FM_TEXT_ENTRY_KEY_SHIFT] = FOCAL_KEYBOARD_SHIFT,
        [FM_TEXT_ENTRY_KEY_DELETE] = FOCAL_KEYBOARD_DELETE,
        [FM_TEXT_ENTRY_KEY_LAYER] = FOCAL_KEYBOARD_LAYER,
        [FM_TEXT_ENTRY_KEY_SPACE] = FOCAL_KEYBOARD_SPACE,
        [FM_TEXT_ENTRY_KEY_RETURN] = FOCAL_KEYBOARD_RETURN,
        [FM_TEXT_ENTRY_KEY_CARET_LEFT] = FOCAL_KEYBOARD_CARET_LEFT,
        [FM_TEXT_ENTRY_KEY_CARET_RIGHT] = FOCAL_KEYBOARD_CARET_RIGHT,
    };
    static const char *const layers[] = {"ABC", "123", "#+="};
    struct Focal_Keyboard *out = &overlay->keyboard;
    struct FM_TextEntryView view;
    unsigned int index;
    overlay->alert_open = 0;
    if (!FM_TextEntry_describe(&view)) return 0;
    if (view.alert[0]) {
        Focal_textSet(&overlay->alert.lines[0], view.alert);
        Focal_textSet(&overlay->alert.accept, "OK");
        overlay->alert.line_count = 1;
        overlay->alert_open = 1;
    }
    memset(out, 0, sizeof *out);
    Focal_textSet(&out->title.label, view.title);
    copy(out->prefix, sizeof out->prefix, view.prefix);
    copy(out->suffix, sizeof out->suffix, view.suffix);
    copy(out->text, sizeof out->text, view.text);
    copy(out->hint, sizeof out->hint, view.hint);
    out->cursor = view.cursor;
    out->shift = view.shift;
    out->focus = view.focus;
    out->focus_visible = view.focus_visible;
    out->accepts = view.accepts;
    out->waiting = view.waiting;
    out->key_count = view.key_count < FOCAL_KEYBOARD_KEYS ? view.key_count : FOCAL_KEYBOARD_KEYS;
    for (index = 0; index < out->key_count; ++index) {
        const struct FM_TextEntryKey *from = &view.keys[index];
        struct Focal_KeyboardKey *key = &out->keys[index];
        key->kind = from->kind < sizeof kinds ? kinds[from->kind] : FOCAL_KEYBOARD_CHARACTER;
        key->row = from->row;
        key->left = from->left;
        key->width = from->width;
        if (from->kind == FM_TEXT_ENTRY_KEY_CHARACTER) key->label[0] = from->character;
        else if (from->kind == FM_TEXT_ENTRY_KEY_LAYER && from->layer < 3u)
            copy(key->label, sizeof key->label, layers[from->layer]);
        else if (from->kind == FM_TEXT_ENTRY_KEY_SPACE) copy(key->label, sizeof key->label, "space");
        else if (from->kind == FM_TEXT_ENTRY_KEY_RETURN) copy(key->label, sizeof key->label, view.action);
    }
    out->alternatives_key = view.alternatives_key;
    out->alternative_count = view.alternative_count;
    out->alternative = view.alternative;
    memcpy(out->alternatives, view.alternatives, sizeof out->alternatives);
    out->characters = view.characters;
    return 1;
}

static void tap(void *context, unsigned int key) { (void)context; (void)FM_TextEntry_tap(key); }
static int hold(void *context, unsigned int key) { (void)context; return FM_TextEntry_hold(key); }
static void choose(void *context, unsigned int choice) { (void)context; FM_TextEntry_choose(choice); }
static void release(void *context, int type) { (void)context; FM_TextEntry_release(type); }
static void place(void *context, unsigned int cursor) { (void)context; FM_TextEntry_place(cursor); }

static void button(void *context, unsigned int pressed)
{
    static const unsigned char buttons[] = {
        [FOCAL_KEYBOARD_UP] = FM_TEXT_ENTRY_UP, [FOCAL_KEYBOARD_DOWN] = FM_TEXT_ENTRY_DOWN,
        [FOCAL_KEYBOARD_LEFT] = FM_TEXT_ENTRY_LEFT, [FOCAL_KEYBOARD_RIGHT] = FM_TEXT_ENTRY_RIGHT,
        [FOCAL_KEYBOARD_ACTIVATE] = FM_TEXT_ENTRY_PRESS, [FOCAL_KEYBOARD_HOLD] = FM_TEXT_ENTRY_HOLD,
        [FOCAL_KEYBOARD_BACK] = FM_TEXT_ENTRY_BACK,
        [FOCAL_KEYBOARD_CARET_BACKWARD] = FM_TEXT_ENTRY_CARET_LEFT,
        [FOCAL_KEYBOARD_CARET_FORWARD] = FM_TEXT_ENTRY_CARET_RIGHT,
        [FOCAL_KEYBOARD_DELETE_BACKWARD] = FM_TEXT_ENTRY_DELETE,
    };
    (void)context;
    if (pressed < sizeof buttons) (void)FM_TextEntry_button((enum FM_TextEntryButton)buttons[pressed]);
}

static const struct Focal_KeyboardDelegate text_keys = {
    .tap = tap, .hold = hold, .choose = choose, .release = release, .button = button, .place = place,
};

int Focal_TextEntryEvent(const struct Focal_Event *event, unsigned int hold_key,
                         unsigned int delete_key)
{
    if (!FM_TextEntry_active()) return 0;
    switch (event->kind) {
    case FOCAL_MOVE:
        button(0, event->direction == FOCAL_UP ? FOCAL_KEYBOARD_UP :
                  event->direction == FOCAL_DOWN ? FOCAL_KEYBOARD_DOWN :
                  event->direction == FOCAL_LEFT ? FOCAL_KEYBOARD_LEFT : FOCAL_KEYBOARD_RIGHT);
        break;
    case FOCAL_ACTIVATE: button(0, FOCAL_KEYBOARD_ACTIVATE); break;
    case FOCAL_BACK: button(0, FOCAL_KEYBOARD_BACK); break;
    case FOCAL_ADJUST:
        button(0, event->amount < 0 ? FOCAL_KEYBOARD_CARET_BACKWARD : FOCAL_KEYBOARD_CARET_FORWARD);
        break;
    case FOCAL_KEY:
        if (hold_key && event->key == hold_key) button(0, FOCAL_KEYBOARD_HOLD);
        else if (delete_key && event->key == delete_key) button(0, FOCAL_KEYBOARD_DELETE_BACKWARD);
        else return 0;
        break;
    default:
        break;
    }
    return 1;
}

static void dismissed(void *context)
{
    struct Focal_TextEntryOverlay *overlay = context;
    overlay->shown = overlay->open;
    Focal_relayout(&overlay->shown);
}

static void alert_answered(void *context, int accepted, int dismissed)
{
    (void)context;
    (void)accepted;
    (void)dismissed;
    (void)FM_TextEntry_button(FM_TEXT_ENTRY_PRESS);
}

static void alert_moved_out(void *context)
{
    struct Focal_TextEntryOverlay *overlay = context;
    overlay->alert_shown = overlay->alert_open;
    Focal_relayout(&overlay->alert_shown);
}

static const struct Focal_ConfirmationDelegate alert_delegate = {
    .answered = alert_answered,
    .moved_out = alert_moved_out,
};

void Focal_TextEntryScreen(struct Focal_TextEntryOverlay *overlay, unsigned int accent,
                           unsigned int hold_key, unsigned int delete_key)
{
    overlay->open = (unsigned char)describe(overlay);
    if (overlay->open) overlay->shown = 1;
    if (overlay->alert_open) overlay->alert_shown = 1;
    if (!overlay->shown && !overlay->alert_shown) return;
    const uint32_t keyboard_id = FOCAL_ID("text-entry-keyboard").id;
    if (overlay->shown) Focal_TextEntryDrawKeyboard((struct Focal_TextKeyboardProps){
        .id = keyboard_id,
        .keyboard = &overlay->keyboard, .delegate = &text_keys, .context = overlay,
        .presented = overlay->open, .accent = accent, .on_dismissed = dismissed,
        .hold_key = hold_key, .delete_key = delete_key});
    if (overlay->alert_shown)
        FOCAL_CONFIRMATION(.id = FOCAL_ID("text-entry-refused").id,
            .dialog = &overlay->alert, .delegate = &alert_delegate, .underneath = keyboard_id,
            .context = overlay, .presented = overlay->alert_open,
            .single = 1, .plain = 1, .accent = accent);
}
