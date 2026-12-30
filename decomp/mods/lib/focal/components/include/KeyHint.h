#ifndef FOCAL_KEY_HINT_H
#define FOCAL_KEY_HINT_H

/* Chips over the picture. A key hint is the key's glyph on a plate in the
 * text color, then what the key does, in the chip material; the accent
 * fills a hint whose state is on. A tap on a hint reports its item. A
 * picture card is a line of text in the chip material: the name and value
 * of what is focused, or a note about it. */

#include <stdint.h>

struct Focal_KeyHintDelegate {
    void (*tapped)(void *context, uint32_t item);
};

struct Focal_KeyHintProps {
    uint32_t id; /* the hint's layer, for a fly-out's anchor; 0: its own */
    const struct Focal_KeyHintDelegate *delegate;
    void *context;
    uint32_t item;     /* the caller's name for the hint, reported by a tap */
    const char *glyph; /* the key, or null for `icon` */
    uint32_t icon;     /* the key as a vector icon */
    const char *label; /* what it does, or null; a '|' draws as a bar */
    uint8_t accent;
};

void Focal_KeyHint(struct Focal_KeyHintProps props);
#define FOCAL_KEY_HINT(key, ...) \
    FOCAL_KEYED(key) Focal_KeyHint((struct Focal_KeyHintProps){__VA_ARGS__})

enum Focal_PictureCardKind {
    FOCAL_PICTURE_CARD_LABEL, /* a name or a value: one line, semibold */
    FOCAL_PICTURE_CARD_NOTE,  /* a sentence: wrapped, regular */
};

struct Focal_PictureCardProps {
    uint32_t item;
    const char *text;
    uint8_t kind; /* enum Focal_PictureCardKind */
};

void Focal_PictureCard(struct Focal_PictureCardProps props);
#define FOCAL_PICTURE_CARD(...) Focal_PictureCard((struct Focal_PictureCardProps){__VA_ARGS__})

#endif
