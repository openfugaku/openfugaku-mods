/* Box and text records for the X-Processor 5 stock widget draw.
 *
 * Private to the stock-display platform parts: a part fills a record on its
 * stack and hands it to FM_StockDisplay_draw (a new draw through every
 * filter) or to a continuation. The record is the 0x68-byte one the UILIB
 * widget draw takes in x0; fields named here are the ones the draw reads for
 * a box or a text item, and the rest stay zero. Kind numbers differ per body
 * and come from the body's located values. */
#ifndef FM_STOCK_DISPLAY_XP5_ITEM_H
#define FM_STOCK_DISPLAY_XP5_ITEM_H

#include <stddef.h>
#include <stdint.h>

/* Alpha is 0..100. */
struct FM_StockDisplayXp5Color {
    uint8_t alpha, blue, green, red;
};

struct FM_StockDisplayXp5Item {
    uint16_t first;                             /* +0x00 */
    uint8_t unnamed_02[6];
    uint64_t resource;                          /* +0x08: 0xff000000 | atlas frame */
    const char *text;                           /* +0x10: NUL-terminated ASCII */
    uint32_t kind;                              /* +0x18 */
    int16_t x, y;                               /* +0x1c */
    uint16_t left, top;                         /* +0x20: where the item is drawn */
    uint16_t width, height;                     /* +0x24: box size, or a text glyph cell */
    uint16_t unnamed_28[2];                     /* read by the draw; zero draws text whole */
    uint32_t horizontal_alignment;              /* +0x2c */
    uint8_t unnamed_30[4];
    int16_t clip_offset_x, clip_offset_y;       /* +0x34 */
    uint16_t clip_width, clip_height;           /* +0x38 */
    uint16_t font_width, font_height;           /* +0x3c */
    uint8_t unnamed_40[4];
    uint16_t scale_x, scale_y;                  /* +0x44: percent, 0 draws as 100 */
    uint8_t layer;                              /* +0x48 */
    uint8_t unnamed_49[3];
    struct FM_StockDisplayXp5Color foreground;  /* +0x4c */
    struct FM_StockDisplayXp5Color background;  /* +0x50 */
    struct FM_StockDisplayXp5Color outline;     /* +0x54 */
    uint8_t unnamed_58[0x10];
};

_Static_assert(sizeof(struct FM_StockDisplayXp5Item) == 0x68, "record size");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, resource) == 0x08, "resource");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, text) == 0x10, "text");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, kind) == 0x18, "kind");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, x) == 0x1c, "x");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, left) == 0x20, "left");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, width) == 0x24, "width");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, horizontal_alignment) == 0x2c, "alignment");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, clip_offset_x) == 0x34, "clip offset");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, clip_width) == 0x38, "clip size");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, font_width) == 0x3c, "font size");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, scale_x) == 0x44, "scale");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, layer) == 0x48, "layer");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, foreground) == 0x4c, "foreground");
_Static_assert(offsetof(struct FM_StockDisplayXp5Item, outline) == 0x54, "outline");

/* A flat rectangle of color at (left, top), width by height, in the logical
 * units of the display stock is drawing. */
void FM_StockDisplayXp5_box(struct FM_StockDisplayXp5Item *item, uint16_t left, uint16_t top,
                            uint16_t width, uint16_t height, struct FM_StockDisplayXp5Color color);

/* Stock's fonts by the item kind that selects them. */
enum FM_StockDisplayXp5Font {
    /* The rear display's status text. */
    FM_STOCK_DISPLAY_XP5_FONT_TEXT,
    /* The viewfinder's smaller status text. */
    FM_STOCK_DISPLAY_XP5_FONT_SMALL_TEXT,
    /* Seven-segment digits: 0..9, '.', '-' and space; other characters draw
     * unrelated artwork. */
    FM_STOCK_DISPLAY_XP5_FONT_DIGITS,
};

/* text in one of stock's fonts at (left, top). cell_width by cell_height is
 * the glyph cell stock's own records of that font carry; in the digit font
 * the width is the advance per character. Neither scales the glyphs. text
 * must stay valid until the draw returns. */
void FM_StockDisplayXp5_text(struct FM_StockDisplayXp5Item *item, enum FM_StockDisplayXp5Font font,
                             const char *text, uint16_t left, uint16_t top, uint16_t cell_width,
                             uint16_t cell_height, struct FM_StockDisplayXp5Color color);

#endif
