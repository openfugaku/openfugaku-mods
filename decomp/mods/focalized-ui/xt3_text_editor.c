/* The text keyboard on the X-T3. lib/text-entry owns the keys and the caret; Focal UI's
 * TextKeyboard draws it over the menu page; this file maps the stock string settings to it. The
 * stock settings block keeps each string at a fixed width, read and written through the stock
 * string getter and setter (target facts setp_get_string, setp_set_string); the setter zero-fills
 * its property and copies a fixed number of bytes, so the source is a zeroed buffer of 256. */
#include "xt3_text_editor.h"
#include "TextKeyboard.h"
#include "focal_components.h"
#include "focal_layout_text.h"
#include "fm_text_entry.h"
#include "fm_text_entry_host.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "input_profile.h"
#include "x70mod.h"
#include "fm_graphics_pool.h"
#include "focal_xt3_stock_ids.h"
#include <string.h>

extern int setp_set_string(unsigned int property, const char *text, unsigned int slot);
extern int setp_get_string(unsigned int property, char *text, unsigned int length, unsigned int slot);
/* The highest folder number in use on the card pictures go to: 0 when it holds none, 999 also when the card cannot
 * be read. */
extern unsigned int storage_highest_folder(void) __attribute__((weak, long_call));
/* The folder the next picture is stored in, "NNNXXXXX": three digits, 100 to 999, and five characters. */
extern int storage_next_folder_set(const char *name) __attribute__((weak, long_call));
/* xt3_menu_screen.c: the rows read the setting again. */
extern void Focalized_xt3MenuRefresh(void);
/* xt3_root.c: the page that is up (1 menu, 2 Q). */
extern int Focalized_xt3RootMenuUp(void);

enum {
    XT3_STRING_BYTES = 256, /* the widest stock string (COPYRIGHT INFO) */
    XT3_UPPERCASE = 1,      /* letters, digits and "_" only, stored in capitals */
    XT3_EXACT = 2,          /* exactly `maximum` characters */
    XT3_FOLDER_FIRST = 100, /* DCF folder numbers */
    XT3_FOLDER_LAST = 999,
};

struct xt3_text_field {
    unsigned short property;
    unsigned char maximum;  /* characters the keyboard accepts */
    unsigned char read;     /* bytes stock reads back */
    unsigned char flags;
    unsigned char kept;     /* leading bytes of stock's string the keyboard leaves as they are */
    const char *title;
};

static const struct xt3_text_field xt3_text_fields[] = {
    /* The AdobeRGB prefix: stock stores four bytes ("_DSF") and its keyboard edits the last three;
     * the leading "_" is what marks an AdobeRGB file name, so it is kept. */
    {FOCALIZED_XT3_PROPERTY_EDIT_FILE_NAME_FIRST, 3, 4, XT3_UPPERCASE | XT3_EXACT, 1, "EDIT FILE NAME"},
    {FOCALIZED_XT3_PROPERTY_EDIT_FILE_NAME_SECOND, 4, 4, XT3_UPPERCASE | XT3_EXACT, 0, "EDIT FILE NAME"},
    {FOCALIZED_XT3_PROPERTY_CREATE_FOLDER, 5, 5, XT3_UPPERCASE | XT3_EXACT, 0, "CREATE FOLDER"},
    {FOCALIZED_XT3_PROPERTY_AUTHOR_INFO, 50, 0x32, 0, 0, "AUTHOR'S INFO"},
    /* Stock keeps 255; the keyboard holds 63. */
    {FOCALIZED_XT3_PROPERTY_COPYRIGHT_INFO, FM_TEXT_ENTRY_MAX, 0xff, 0, 0, "COPYRIGHT INFO"},
    {FOCALIZED_XT3_PROPERTY_EDIT_CUSTOM_NAME, 25, 0x1a, 0, 0, "EDIT CUSTOM NAME"},
};

static const struct xt3_text_field *xt3_field;
static unsigned char xt3_accent;
/* CREATE FOLDER: the new folder's number, as text; empty on a body without the folder calls. */
static char xt3_folder_number[4];

static const struct xt3_text_field *field_of(unsigned int property)
{
    unsigned int index;
    for (index = 0; index < sizeof xt3_text_fields / sizeof xt3_text_fields[0]; ++index)
        if (xt3_text_fields[index].property == property) return &xt3_text_fields[index];
    return 0;
}

int Focalized_xt3TextEditorHasField(unsigned int property) { return field_of(property) != 0; }

static int is_name_character(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

static int validate(const char *text)
{
    unsigned int length = (unsigned int)strlen(text), index;
    if (!xt3_field) return 0;
    if ((xt3_field->flags & XT3_EXACT) && length != xt3_field->maximum) return 0;
    if (xt3_field->flags & XT3_UPPERCASE)
        for (index = 0; index < length; ++index)
            if (!is_name_character(text[index])) return 0;
    return 1;
}

/* Stock's CREATE FOLDER screen offers the number after the highest one in use, or 100 on a card without folders.
 * 0 when none is left or the card cannot be read. */
static int folder_number_read(void)
{
    unsigned int number = (unsigned short)storage_highest_folder();
    number = number ? number + 1u : XT3_FOLDER_FIRST;
    if (number < XT3_FOLDER_FIRST || number > XT3_FOLDER_LAST) return 0;
    xt3_folder_number[0] = (char)('0' + number / 100u);
    xt3_folder_number[1] = (char)('0' + number / 10u % 10u);
    xt3_folder_number[2] = (char)('0' + number % 10u);
    return 1;
}

/* The setting alone holds only the five characters: stock's SET also names the folder of the next picture. */
static int folder_create(const char *name)
{
    char folder[9] = {0};
    if (!folder_number_read()) return 0;
    memcpy(folder, xt3_folder_number, 3);
    memcpy(folder + 3, name, 5);
    return storage_next_folder_set(folder) == 0;
}

/* The accepted text goes to stock's string setter; BACK (null) keeps what stock holds. */
static void done(const char *text)
{
    char stored[XT3_STRING_BYTES];
    unsigned int index;
    const struct xt3_text_field *field = xt3_field;
    xt3_field = 0;
    if (!text || !field) return;
    memset(stored, 0, sizeof stored);
    if (field->kept) { /* the bytes stock holds in front of the edited part stay */
        (void)setp_get_string(field->property, stored, field->read, 0);
        memset(stored + field->kept, 0, sizeof stored - field->kept);
    }
    for (index = 0; text[index] && index < field->maximum; ++index) {
        char c = text[index];
        stored[field->kept + index] = (field->flags & XT3_UPPERCASE) && c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    }
    if (xt3_folder_number[0]) {
        if (!folder_create(stored)) { /* the keyboard says so and keeps the text */
            xt3_field = field;
            FM_TextEntry_refuse("NO CARD OR NO FOLDER NUMBER LEFT");
            return;
        }
        FM_TextEntry_close();
    }
    (void)setp_set_string(field->property, stored, 0);
    Focalized_xt3MenuRefresh();
}

int Focalized_xt3TextEditorOpen(unsigned int property, unsigned int accent)
{
    char current[XT3_STRING_BYTES];
    unsigned int index;
    const struct xt3_text_field *field = field_of(property);
    struct FM_TextEntryRequest request = {0};
    if (!field || FM_TextEntry_active()) return 0;
    memset(current, 0, sizeof current);
    (void)setp_get_string(property, current, field->read, 0);
    /* Only printable characters the keyboard can show, and no more than it holds. */
    for (index = field->kept; index < field->kept + field->maximum && current[index]; ++index)
        if ((unsigned char)current[index] < 32 || (unsigned char)current[index] > 126) break;
    current[index] = 0;
    request.title = field->title;
    request.initial = current + field->kept;
    request.maximum = field->maximum;
    request.validate = validate;
    request.done = done;
    memset(xt3_folder_number, 0, sizeof xt3_folder_number);
    if (property == FOCALIZED_XT3_PROPERTY_CREATE_FOLDER && storage_highest_folder && storage_next_folder_set) {
        if (!folder_number_read()) memcpy(xt3_folder_number, "---", 3);
        request.prefix = xt3_folder_number;
        request.waiting = field->title;
    }
    xt3_field = field;
    xt3_accent = (unsigned char)accent;
    if (FM_TextEntry_open(&request)) return 1;
    xt3_field = 0;
    return 0;
}

int Focalized_xt3TextEditorActive(void) { return FM_TextEntry_active(); }
void Focalized_xt3TextEditorClose(void) { FM_TextEntry_cancel(); }

int FM_TextEntryHost_presenting(void) { return Focalized_xt3RootMenuUp(); }
void FM_TextEntryHost_redraw(void) { FM_FocalHost_redraw(); }
/* No stock keyboard backs this body: the keyboard opens only over the root menu. */
int FM_TextEntryHost_canOpenStock(void) { return 0; }

/* The keyboard's page: what the layout draws it from, and whether it still shows (it stays declared
 * until it has moved out). */
static struct Focal_Keyboard *xt3_keyboard; /* in the graphics-pool reservation, taken on first use */
static unsigned char xt3_keyboard_open, xt3_keyboard_shown;

static void copy(char *out, unsigned int capacity, const char *text)
{
    unsigned int i = 0;
    for (; text && text[i] && i + 1u < capacity; ++i) out[i] = text[i];
    out[i] = 0;
}

static int describe(struct Focal_Keyboard *out)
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
    struct FM_TextEntryView view;
    unsigned int index;
    if (!FM_TextEntry_describe(&view)) return 0;
    memset(out, 0, sizeof *out);
    Focal_textSet(&out->title.label, view.alert[0] ? view.alert : view.title);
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

static const struct Focal_KeyboardDelegate xt3_keys = {
    .tap = tap, .hold = hold, .choose = choose, .release = release, .button = button, .place = place,
};

/* The buttons: the camera's own (the rear dial moves the caret, Q is the long press on the focused
 * key; the X-T3 has no delete button the page binds). */
int Focalized_xt3TextEditorEvent(const struct Focal_Event *event)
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
        switch (event->key) {
        case FOCALIZED_KEY_QUICK_MENU: button(0, FOCAL_KEYBOARD_HOLD); break;
        case FOCALIZED_KEY_DELETE: button(0, FOCAL_KEYBOARD_DELETE_BACKWARD); break;
        default: return 0;
        }
        break;
    default:
        break;
    }
    return 1;
}

static void dismissed(void *context)
{
    (void)context;
    xt3_keyboard_shown = xt3_keyboard_open;
    Focal_relayout(&xt3_keyboard_shown);
}

void Focalized_xt3TextEditorScreen(void)
{
    if (!xt3_keyboard) xt3_keyboard = FM_graphics_pool_data(sizeof *xt3_keyboard);
    if (!xt3_keyboard) return;
    xt3_keyboard_open = (unsigned char)describe(xt3_keyboard);
    if (xt3_keyboard_open) xt3_keyboard_shown = 1;
    if (!xt3_keyboard_shown) return;
    FOCAL_TEXT_KEYBOARD(
        .id = FOCAL_ID("xt3-keyboard").id,
        .keyboard = xt3_keyboard, .delegate = &xt3_keys, .context = 0,
        .presented = xt3_keyboard_open, .accent = xt3_accent,
        .on_dismissed = dismissed, .hold_key = FOCALIZED_KEY_QUICK_MENU,
        .delete_key = FOCALIZED_KEY_DELETE);
}
