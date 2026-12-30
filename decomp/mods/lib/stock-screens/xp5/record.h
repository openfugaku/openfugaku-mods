/* The stock widget draw's record (0x68 bytes), and a filled box as text. No
 * stock name: host tested.
 *
 * Record fields and the box method are ILFforever's (xh2-533-battery-page,
 * commit f4b9115098): a run of spaces with a background fills its cells. A
 * space advances half the font width + 2 units, and one run is at most 80
 * units high. */
#ifndef FM_STOCK_SCREENS_XP5_RECORD_H
#define FM_STOCK_SCREENS_XP5_RECORD_H

#include <stddef.h>
#include <stdint.h>

struct FM_StockScreensXp5_Record {
    uint64_t unused_00, resource;
    const char *text;
    uint32_t kind;
    int16_t x, y;
    uint16_t clip_x, clip_y, width, height;
    int16_t max_width;
    uint16_t spacing;
    uint32_t horizontal_align, vertical_align;
    int16_t clip_offset_x, clip_offset_y;
    uint16_t clip_width, clip_height, font_width, font_height;
    uint32_t line_height;
    uint16_t scale_x, scale_y;
    uint8_t layer, unused_49[3];
    uint8_t text_alpha, text_blue, text_green, text_red;
    uint8_t back_alpha, back_blue, back_green, back_red;
    uint8_t outline_alpha, outline_blue, outline_green, outline_red;
    uint16_t angle, unused_5a; /* degrees: 0, 90, 270 */
    uint32_t unused_5c[3];
};
_Static_assert(sizeof(void *) != 8 || sizeof(struct FM_StockScreensXp5_Record) == 0x68, "stock widget record");
_Static_assert(sizeof(void *) != 8 || offsetof(struct FM_StockScreensXp5_Record, font_width) == 0x3c, "font width");
_Static_assert(sizeof(void *) != 8 || offsetof(struct FM_StockScreensXp5_Record, text_alpha) == 0x4c, "text color");
_Static_assert(sizeof(void *) != 8 || offsetof(struct FM_StockScreensXp5_Record, outline_alpha) == 0x54, "outline");
_Static_assert(sizeof(void *) != 8 || offsetof(struct FM_StockScreensXp5_Record, angle) == 0x58, "angle");

enum { FM_STOCK_SCREENS_XP5_LABEL = 0, FM_STOCK_SCREENS_XP5_TEXT = 0x11, FM_STOCK_SCREENS_XP5_SPACES = 50, FM_STOCK_SCREENS_XP5_RUN_HEIGHT = 80 };

static inline void FM_StockScreensXp5_record(struct FM_StockScreensXp5_Record *record, int x, int y,
                                             const char *text, int font_width, int font_height)
{
    for (size_t i = 0; i < sizeof *record; ++i)
        ((volatile unsigned char *)record)[i] = 0;
    record->text = text;
    record->kind = FM_STOCK_SCREENS_XP5_TEXT;
    record->x = (int16_t)x;
    record->y = (int16_t)y;
    record->max_width = 860;
    record->spacing = 40;
    record->font_width = (uint16_t)font_width;
    record->font_height = (uint16_t)font_height;
    record->line_height = (uint32_t)font_height;
    record->layer = 1;
}

/* One character of stock's shooting readouts: kind 0. That font has one size, 14 by
 * 30 pixels a cell; the scale enlarges a glyph in place and leaves the advance
 * as it is, so a string of another size is a record per character. */
enum { FM_STOCK_SCREENS_XP5_LABEL_HEIGHT = 30 };
static inline void FM_StockScreensXp5_labelRecord(struct FM_StockScreensXp5_Record *record, int x, int y,
                                                  const char character[2], int cell_width, int cell_height)
{
    for (size_t i = 0; i < sizeof *record; ++i)
        ((volatile unsigned char *)record)[i] = 0;
    record->text = character;
    record->kind = FM_STOCK_SCREENS_XP5_LABEL;
    record->x = (int16_t)x;
    record->y = (int16_t)y;
    record->width = (uint16_t)cell_width;
    record->height = (uint16_t)cell_height;
    record->max_width = (int16_t)(2 * cell_width);
    record->spacing = (uint16_t)cell_height;
    record->scale_x = record->scale_y = (uint16_t)(cell_height * 100 / FM_STOCK_SCREENS_XP5_LABEL_HEIGHT);
    record->layer = 1;
    record->outline_alpha = 80;
}

/* Turn a record: a whole text of kind 0x11, or one label character. Stock turns it
 * about the center of its cell, width by height before the turn, so this puts that
 * center where the turned cell has it: x is its left edge, y its lower end. The angle is 270 in both portrait positions, because for one of
 * them stock turns the whole output by 180 degrees. At 270 stock would set the
 * characters of a longer label backward. The angle field and the geometry are
 * ILFforever's (X-H2 5.33, commit cc2844bf36). */
enum { FM_STOCK_SCREENS_XP5_TURNED = 270 };
static inline void FM_StockScreensXp5_turn(struct FM_StockScreensXp5_Record *record, int x, int y,
                                           int width, int height)
{
    record->x = (int16_t)(x + height / 2 - width / 2);
    record->y = (int16_t)(y - width / 2 - height / 2);
    record->angle = FM_STOCK_SCREENS_XP5_TURNED;
}

/* How many spaces of what font width come closest to `width`. */
struct FM_StockScreensXp5_Run {
    int spaces, font_width;
};

static inline struct FM_StockScreensXp5_Run FM_StockScreensXp5_run(int width)
{
    struct FM_StockScreensXp5_Run best = {1, width * 2 - 4};
    int error = 9999;
    if (width < 20)
        return best;
    for (int font = 12; font <= 28; font += 2) {
        const int advance = font / 2 + 2;
        int spaces = (width + advance / 2) / advance;
        if (spaces > FM_STOCK_SCREENS_XP5_SPACES)
            spaces = FM_STOCK_SCREENS_XP5_SPACES;
        const int miss = spaces * advance > width ? spaces * advance - width : width - spaces * advance;
        if (miss < error) {
            error = miss;
            best = (struct FM_StockScreensXp5_Run){spaces, font};
        }
    }
    return best;
}

#endif
