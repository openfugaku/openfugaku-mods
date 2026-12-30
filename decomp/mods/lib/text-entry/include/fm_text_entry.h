#ifndef FM_TEXT_ENTRY_H
#define FM_TEXT_ENTRY_H

/* The text keyboard (README.md): a modern touch and button keyboard over the
 * page that opened it. Letters with shift and caps lock, a number layer and a
 * symbol layer, every printable ASCII character, long-press alternatives, and
 * a caret that typing and deleting work at. Focalized UI draws its hosted
 * page from FM_TextEntry_describe, passing buttons and touches to the calls
 * below. The X-E2's stock cards use the stock button grid and share the text
 * session. Every input call is made on the UI task. */

#include <stdint.h>

#define FM_TEXT_ENTRY_MAX 63u
/* Shared editing also serves 64-digit WPA2 keys; normal sessions retain
 * their existing FM_TEXT_ENTRY_MAX limit. */
#define FM_TEXT_ENTRY_CAPACITY 64u
#define FM_TEXT_ENTRY_TITLE 64u
/* The longest fixed affix (a field's own prefix or extension the keyboard
 * shows but does not edit). */
#define FM_TEXT_ENTRY_AFFIX 16u
#define FM_TEXT_ENTRY_ACTION 12u
#define FM_TEXT_ENTRY_ALERT 64u
/* The most keys one layer has, its rows (the first is the bar of caret keys
 * above the others), and the most long-press choices. */
#define FM_TEXT_ENTRY_KEYS 33u
#define FM_TEXT_ENTRY_ROWS 5u
#define FM_TEXT_ENTRY_ALTERNATIVES 4u
/* What a long press on the focused key does, as shown. */
#define FM_TEXT_ENTRY_HINT 16u
/* Key places and widths are in tenths of a letter key; a row is 100. */
#define FM_TEXT_ENTRY_ROW_WIDTH 100u

enum FM_TextEntryOption {
    FM_TEXT_ENTRY_OVER_PICTURE = 1u,
    FM_TEXT_ENTRY_SHIFT_AT_START = 2u,
    FM_TEXT_ENTRY_LETTERED_ICON = 4u,
};

/* The characters a field takes, which decides what the layers offer: the
 * whole keyboard, or the camera's name fields (capitals and digits only, with
 * the shift locked, no space and no symbols, and digits offered by the layer
 * key alone), or the digits and punctuation of a ratio, as `FM_TextEntry__keys_for` lays them out. */
enum FM_TextEntryCharset {
    FM_TEXT_ENTRY_CHARSET_ANY = 0,
    FM_TEXT_ENTRY_CHARSET_UPPER_NAME = 1,
    FM_TEXT_ENTRY_CHARSET_RATIO = 2,
    FM_TEXT_ENTRY_CHARSET_IP = 3,
};

/* `title` heads the keyboard, `initial` fills its field and `action` labels
 * its return key ("OK" when null). Strings are copied. `validate` decides
 * whether the return key accepts the text; `done` runs with the accepted
 * text, or with NULL when BACK closes the keyboard. With `waiting`, the
 * keyboard stays open once `done` has the text: it puts its keys away and
 * waits under the `waiting` title until FM_TextEntry_close or
 * FM_TextEntry_refuse; BACK still closes it. */
struct FM_TextEntryRequest {
    const char *title, *initial, *action, *waiting;
    /* Fixed text the field keeps around the editable part, drawn dim before
     * and after it and never typed or deleted (an Adobe RGB name's leading
     * underscore, a file name's "0000.JPG"). Copied. */
    const char *prefix, *suffix;
    unsigned int maximum; /* 1 to FM_TEXT_ENTRY_MAX bytes */
    int (*validate)(const char *text);
    void (*done)(const char *text);
    uint8_t options; /* enum FM_TextEntryOption */
    uint8_t charset; /* enum FM_TextEntryCharset */
};

/* The menu presenter supplies its current ownership and requests its own
 * layout when the keyboard changes. Register both callbacks together. */
void FM_TextEntry_setPresenter(int (*active)(void), void (*redraw)(void));
/* A page that draws the keyboard itself while it names something: it goes before the presenter, which
 * stays set. 0 ends the loan. */
void FM_TextEntry_lendPresenter(int (*active)(void), void (*redraw)(void));
/* Whether a menu can host the overlay now. */
int FM_TextEntry_menuPresenting(void);

/* 1 when the keyboard opened over the current page, else 0. Without a
 * presenter, an offered stock keyboard can open for immediate validation
 * with the default return action. */
int FM_TextEntry_open(const struct FM_TextEntryRequest *request);
void FM_TextEntry_cancel(void);
int FM_TextEntry_active(void);
/* 1 while an accepted text waits for its outcome (the request's `waiting`). */
int FM_TextEntry_waiting(void);
/* The waiting text was taken: the keyboard closes. */
void FM_TextEntry_close(void);
/* The waiting text was refused: the keyboard returns to editing it, under
 * `alert` (copied) until it is acknowledged. */
void FM_TextEntry_refuse(const char *alert);

enum FM_TextEntryLayer {
    FM_TEXT_ENTRY_LETTERS,
    FM_TEXT_ENTRY_NUMBERS,
    FM_TEXT_ENTRY_SYMBOLS,
};

enum FM_TextEntryShift {
    FM_TEXT_ENTRY_SHIFT_OFF,
    FM_TEXT_ENTRY_SHIFT_ONCE,   /* the next letter only */
    FM_TEXT_ENTRY_SHIFT_LOCKED, /* caps lock */
};

enum FM_TextEntryKeyKind {
    FM_TEXT_ENTRY_KEY_CHARACTER,
    FM_TEXT_ENTRY_KEY_SHIFT,
    FM_TEXT_ENTRY_KEY_DELETE,
    FM_TEXT_ENTRY_KEY_LAYER, /* opens `layer` */
    FM_TEXT_ENTRY_KEY_SPACE,
    FM_TEXT_ENTRY_KEY_RETURN,
    FM_TEXT_ENTRY_KEY_CARET_LEFT, /* moves the caret; a long press to the start */
    FM_TEXT_ENTRY_KEY_CARET_RIGHT, /* moves the caret; a long press to the end */
    FM_TEXT_ENTRY_KEY_CLEAR,
    FM_TEXT_ENTRY_KEY_RESET,
};

struct FM_TextEntryKey {
    uint8_t kind;      /* enum FM_TextEntryKeyKind */
    char character;    /* CHARACTER: what it types now, shift applied */
    uint8_t layer;     /* LAYER: enum FM_TextEntryLayer */
    uint8_t row;       /* 0 to FM_TEXT_ENTRY_ROWS - 1, top first */
    uint8_t left, width; /* tenths of a letter key */
};

/* The keyboard as shown. Keys are the current layer's, row by row, left to
 * right. Strings stay valid while the keyboard is open. */
struct FM_TextEntryView {
    const char *title, *text, *action;
    /* The field's fixed affixes, empty when none (see the request). */
    const char *prefix, *suffix;
    /* Why the text was refused, shown over the keyboard until acknowledged;
     * empty when nothing. */
    const char *alert;
    /* What a long press on the focused key does: its choices ("e  E  3") or
     * its action ("DELETE WORD"); empty when nothing. */
    const char *hint;
    uint8_t cursor; /* the caret: the byte of `text` it stands before */
    uint8_t layer, shift, options;
    uint8_t focus;         /* the key buttons act on */
    uint8_t focus_visible; /* a button moved or used it since the last touch */
    uint8_t accepts;       /* the return key accepts the text */
    uint8_t waiting;       /* the text was accepted and waits; the keys are away */
    uint8_t key_count;
    struct FM_TextEntryKey keys[FM_TEXT_ENTRY_KEYS];
    /* An open long-press choice: its key, its characters (the key's own
     * first) and the chosen one. alternative_count is 0 when none is open. */
    uint8_t alternatives_key, alternative_count, alternative;
    char alternatives[FM_TEXT_ENTRY_ALTERNATIVES];
    /* Every character a layer or a long press can show. */
    const char *characters;
};
/* 1 and the Focal keyboard in *out while it is open over the page, else 0. */
int FM_TextEntry_describe(struct FM_TextEntryView *out);

/* Buttons: the presenter's directions, activate, hold (Q on the X70), back,
 * the caret's moves (the dial) and delete (the camera's delete button). HOLD
 * is a long press on the focused key: it opens its choices, deletes a word
 * on DELETE, or takes the caret to the start or the end on a caret key.
 * While choices are open, LEFT and RIGHT pick one, PRESS types it, and HOLD
 * or BACK closes them. While the text waits only BACK acts (it closes the
 * keyboard); while an alert shows, PRESS, HOLD or BACK acknowledges it. 1
 * when the keyboard took the button. */
enum FM_TextEntryButton {
    FM_TEXT_ENTRY_UP,
    FM_TEXT_ENTRY_DOWN,
    FM_TEXT_ENTRY_LEFT,
    FM_TEXT_ENTRY_RIGHT,
    FM_TEXT_ENTRY_PRESS,
    FM_TEXT_ENTRY_HOLD,
    FM_TEXT_ENTRY_BACK,
    FM_TEXT_ENTRY_CARET_LEFT,
    FM_TEXT_ENTRY_CARET_RIGHT,
    FM_TEXT_ENTRY_DELETE,
};
int FM_TextEntry_button(enum FM_TextEntryButton button);

/* Touch. A tap types or acts on key `index` of the shown layer. A hold
 * opens its long-press choices (a character key with some), deletes a word
 * (DELETE) or takes the caret to an end (a caret key); 0 when it does none.
 * While choices are open, `choose` picks one as the finger moves and
 * `release` types it (1) or closes them (0). `place` puts the caret before
 * byte `cursor` of the text (its end when past it). */
int FM_TextEntry_tap(unsigned int index);
int FM_TextEntry_hold(unsigned int index);
void FM_TextEntry_choose(unsigned int alternative);
void FM_TextEntry_release(int type);
void FM_TextEntry_place(unsigned int cursor);

/* Published for walkthroughs and the debugger; nothing else reads or writes
 * it. `text` is the field's text, `length` its bytes, `cursor` the caret;
 * `keys` the shown layer's. */
struct FM_TextEntryState {
    uint8_t opened, layer, shift, focus;
    uint8_t focus_visible, alternative_count, alternative, length;
    char text[FM_TEXT_ENTRY_CAPACITY + 1];
    uint8_t key_count;
    struct FM_TextEntryKey keys[FM_TEXT_ENTRY_KEYS];
    char alternatives[FM_TEXT_ENTRY_ALTERNATIVES]; /* the open long-press choices */
    uint8_t cursor;
    uint8_t waiting, alerting; /* the text waits; an alert shows */
    /* The field's character set and fixed affixes (see the request). */
    uint8_t charset;
    char prefix[FM_TEXT_ENTRY_AFFIX], suffix[FM_TEXT_ENTRY_AFFIX];
};
extern struct FM_TextEntryState FM_TextEntry_state;

/* Published only by the stock renderer. Layout and focus index the checked
 * stock tables, and first is the first shown byte of the shared text. */
struct FM_TextEntryNativeState { uint8_t opened, layout, focus, first; };
extern struct FM_TextEntryNativeState FM_TextEntry_nativeState;

#endif
