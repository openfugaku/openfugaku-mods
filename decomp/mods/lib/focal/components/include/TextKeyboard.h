#ifndef FOCAL_TEXT_KEYBOARD_H
#define FOCAL_TEXT_KEYBOARD_H

/* A hosted page's text keyboard (lib/text-entry on the camera), presented
 * over the page as a phone keyboard: the title with its back button, the text
 * as a document with its blinking caret, and a tray of keys filling
 * the screen's width under a bar of caret keys. Taps type, a long press
 * shows a key's choices, and the buttons move a focus ring over the keys; a
 * touch in the text places the caret, and a long press on space turns the
 * keyboard into a trackpad that moves it. The keyboard's own model decides
 * what every key does; this draws it and reports touches and buttons. */

#include "focal_list_page.h"
#include <stdint.h>

#define FOCAL_KEYBOARD_KEYS 43u
/* Rows of keys; the first is the bar above the tray. */
#define FOCAL_KEYBOARD_ROWS 5u
#define FOCAL_KEYBOARD_ALTERNATIVES 4u
#define FOCAL_KEYBOARD_TEXT 64u
#define FOCAL_KEYBOARD_HINT 16u
/* A field's fixed affixes (see fm_text_entry.h's prefix and suffix). */
#define FOCAL_KEYBOARD_AFFIX 16u
/* A row is this many units wide; key places and widths use them. */
#define FOCAL_KEYBOARD_ROW_UNITS 100u
#define FOCAL_KEYBOARD_Z 50

enum Focal_KeyboardKeyKind {
    FOCAL_KEYBOARD_CHARACTER,
    FOCAL_KEYBOARD_SHIFT,
    FOCAL_KEYBOARD_DELETE,
    FOCAL_KEYBOARD_LAYER,  /* its label names the layer it opens */
    FOCAL_KEYBOARD_SPACE,
    FOCAL_KEYBOARD_RETURN, /* its label is the action */
    FOCAL_KEYBOARD_CARET_LEFT,
    FOCAL_KEYBOARD_CARET_RIGHT,
};

enum Focal_KeyboardShift {
    FOCAL_KEYBOARD_SHIFT_OFF,
    FOCAL_KEYBOARD_SHIFT_ONCE,
    FOCAL_KEYBOARD_SHIFT_LOCKED,
};

struct Focal_KeyboardKey {
    uint8_t kind;        /* enum Focal_KeyboardKeyKind */
    uint8_t row;         /* top first */
    uint8_t left, width; /* row units */
    char label[12];
};

struct Focal_Keyboard {
    struct Focal_Row title;
    char text[FOCAL_KEYBOARD_TEXT];
    /* Fixed text the field keeps before and after `text`: drawn dim, never
     * edited. Empty when the field has none. */
    char prefix[FOCAL_KEYBOARD_AFFIX], suffix[FOCAL_KEYBOARD_AFFIX];
    /* What the hold key does to the focused key (its choices, or an action),
     * shown beside the hold key's cap while the focus ring shows; empty for
     * nothing. */
    char hint[FOCAL_KEYBOARD_HINT];
    uint8_t cursor;        /* the caret: the byte of `text` it stands before */
    uint8_t shift;         /* enum Focal_KeyboardShift */
    uint8_t focus;         /* the key the buttons act on */
    uint8_t focus_visible; /* draw the focus ring */
    uint8_t accepts;       /* the return key takes the text */
    uint8_t waiting;       /* the text was taken and waits: no keys, no caret */
    uint8_t over_picture; /* draw over live view through the material */
    uint8_t letter_preview; /* the document shows a live monogram */
    uint8_t key_count;
    struct Focal_KeyboardKey keys[FOCAL_KEYBOARD_KEYS];
    /* An open long-press choice over key `alternatives_key`. */
    uint8_t alternatives_key, alternative_count, alternative;
    char alternatives[FOCAL_KEYBOARD_ALTERNATIVES];
    /* Every character the keyboard can show, on any layer or as a long
     * press's choice, prepared when it opens; NULL for none. */
    const char *characters;
};

/* The buttons the keyboard passes on: the directions, activate, hold (the
 * props' `hold_key`: a long press on the focused key), back, the caret's
 * moves (the dial) and delete (the props' `delete_key`). The title's back
 * button sends BACK. */
enum Focal_KeyboardButton {
    FOCAL_KEYBOARD_UP,
    FOCAL_KEYBOARD_DOWN,
    FOCAL_KEYBOARD_LEFT,
    FOCAL_KEYBOARD_RIGHT,
    FOCAL_KEYBOARD_ACTIVATE,
    FOCAL_KEYBOARD_HOLD,
    FOCAL_KEYBOARD_BACK,
    FOCAL_KEYBOARD_CARET_BACKWARD,
    FOCAL_KEYBOARD_CARET_FORWARD,
    FOCAL_KEYBOARD_DELETE_BACKWARD,
};

/* What the keyboard's model does with touches and buttons. `hold` returns
 * nonzero when the key took the hold (its choices opened, or it acted).
 * `place` puts the caret before byte `cursor` of the text. */
struct Focal_KeyboardDelegate {
    void (*tap)(void *context, unsigned int key);
    int (*hold)(void *context, unsigned int key);
    void (*choose)(void *context, unsigned int alternative);
    void (*release)(void *context, int type);
    void (*button)(void *context, unsigned int button); /* enum Focal_KeyboardButton */
    void (*place)(void *context, unsigned int cursor);
};

struct Focal_TextKeyboardProps {
    uint32_t id;
    const struct Focal_Keyboard *keyboard; /* kept by the caller while declared */
    const struct Focal_KeyboardDelegate *delegate;
    void *context;
    uint8_t presented; /* 0 slides it away; keep declaring it until dismissed */
    uint8_t accent;    /* the return key's accent (Focal_Theme_accent) */
    uint16_t hold_key;   /* the app key (FOCAL_KEY) that holds the focused key; 0 none */
    uint16_t delete_key; /* the app key that deletes before the caret; 0 none */
    void (*on_dismissed)(void *context);
};

void Focal_TextKeyboard(struct Focal_TextKeyboardProps props);
/* The text-entry overlay reaches this renderer only while the keyboard is shown. */
extern void (*const Focal_TextEntryDrawKeyboard)(struct Focal_TextKeyboardProps props);
#define FOCAL_TEXT_KEYBOARD(...) Focal_TextKeyboard((struct Focal_TextKeyboardProps){__VA_ARGS__})

/* Key `index`'s box in the tray of `width` by `height`, which the keyboard
 * lays out at the bottom of the screen; the bar's keys are at its top. */
struct Focal_KeyboardBox {
    float x, y, width, height;
};
float Focal_TextKeyboard_trayHeight(float screen_height);
int Focal_TextKeyboard_keyBox(const struct Focal_Keyboard *keyboard, unsigned int index,
                              float width, float height, struct Focal_KeyboardBox *out);

#endif
