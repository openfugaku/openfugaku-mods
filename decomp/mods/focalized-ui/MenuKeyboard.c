/* Portable adapter from lib/text-entry's model to Focal UI's text keyboard. */
#include "menu_modal.h"
#include "TextKeyboard.h"
#include "../lib/text-entry/include/fm_text_entry.h"
#include <string.h>

extern int FM_TextEntry_describe(struct FM_TextEntryView *) __attribute__((weak));
extern int FM_TextEntry_tap(unsigned int) __attribute__((weak));
extern int FM_TextEntry_hold(unsigned int) __attribute__((weak));
extern void FM_TextEntry_choose(unsigned int) __attribute__((weak));
extern void FM_TextEntry_release(int) __attribute__((weak));
extern int FM_TextEntry_button(enum FM_TextEntryButton) __attribute__((weak));
extern void FM_TextEntry_place(unsigned int) __attribute__((weak));

static void copy(char *out, unsigned int capacity, const char *text)
{
    unsigned int i = 0;
    for (; text && text[i] && i + 1u < capacity; ++i) out[i] = text[i];
    out[i] = 0;
}

int Focalized_menuModalKeyboard(struct Focal_Keyboard *out)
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
    static const char *const layers[] = {
        [FM_TEXT_ENTRY_LETTERS] = "ABC", [FM_TEXT_ENTRY_NUMBERS] = "123",
        [FM_TEXT_ENTRY_SYMBOLS] = "#+=",
    };
    static struct FM_TextEntryView view;
    if (!FM_TextEntry_describe || !FM_TextEntry_describe(&view)) return 0;
    if (!out) return 1;
    memset(out, 0, sizeof *out);
    /* The former X70 row-label adapter supplied only label_text. The output
     * row was zeroed first, so copying the text into its label is equivalent. */
    copy(out->title.label.utf8, sizeof out->title.label.utf8, view.title);
    copy(out->text, sizeof out->text, view.text);
    copy(out->hint, sizeof out->hint, view.hint);
    out->cursor = view.cursor;
    out->shift = view.shift;
    out->focus = view.focus;
    out->focus_visible = view.focus_visible;
    out->accepts = view.accepts;
    out->waiting = view.waiting;
    out->over_picture = (view.options & FM_TEXT_ENTRY_OVER_PICTURE) != 0;
    out->letter_preview = (view.options & FM_TEXT_ENTRY_LETTERED_ICON) != 0;
    out->key_count = view.key_count < FOCAL_KEYBOARD_KEYS ? view.key_count : FOCAL_KEYBOARD_KEYS;
    for (unsigned int i = 0; i < out->key_count; ++i) {
        const struct FM_TextEntryKey *from = &view.keys[i];
        struct Focal_KeyboardKey *key = &out->keys[i];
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

static void keyboard_tap(void *context, unsigned int key)
{
    (void)context;
    if (FM_TextEntry_tap) (void)FM_TextEntry_tap(key);
}

static int keyboard_hold(void *context, unsigned int key)
{
    (void)context;
    return FM_TextEntry_hold ? FM_TextEntry_hold(key) : 0;
}

static void keyboard_choose(void *context, unsigned int alternative)
{
    (void)context;
    if (FM_TextEntry_choose) FM_TextEntry_choose(alternative);
}

static void keyboard_release(void *context, int type)
{
    (void)context;
    if (FM_TextEntry_release) FM_TextEntry_release(type);
}

static void keyboard_button(void *context, unsigned int button)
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
    if (FM_TextEntry_button && button < sizeof buttons)
        (void)FM_TextEntry_button((enum FM_TextEntryButton)buttons[button]);
}

static void keyboard_place(void *context, unsigned int cursor)
{
    (void)context;
    if (FM_TextEntry_place) FM_TextEntry_place(cursor);
}

const struct Focal_KeyboardDelegate Focalized_menuModalKeyboardDelegate = {
    .tap = keyboard_tap, .hold = keyboard_hold, .choose = keyboard_choose,
    .release = keyboard_release, .button = keyboard_button, .place = keyboard_place,
};
