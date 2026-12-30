/* The zone readout's glyph sheet as one 8-bit coverage mask, tinted when it is
 * drawn (zone_font.generated.c holds the mask and the glyph table; gen_font.py
 * writes it from assets/glyphs.png and assets/glyphs.json).
 *
 * The sheet used to be two 28,600-byte A,B,G,R images, one per ink. One mask
 * plus a tint at draw time keeps the same coverage and therefore the same
 * pixels on screen, and costs a fifth of the space. The line is composited
 * into one static buffer because the OSD object keeps the pixel pointer until
 * the stock pass draws it. */
#ifndef ZONE_FOCUS_FONT_H
#define ZONE_FOCUS_FONT_H

#include "fm_focus_distance.h"

/* One glyph of the sheet: it starts at pixel column x, is width pixels wide
 * and the sheet's full height; the pen advances by advance after it. */
struct zone_glyph {
    unsigned char ch, width, advance, pad;
    unsigned short x, pad2;
};

/* Widest readout the formatter can produce: "H 99.9m > 99.9m - 99.9m" needs
 * 227 pixels of advance and 241 with the last glyph's box at the sheet's
 * advances. 256 leaves room; a longer line is refused rather than clipped. */
#define ZONE_LINE_MAX_W 256u
/* Bytes of the runtime line buffer: one A,B,G,R pixel per column and row. */
#define ZONE_LINE_BYTES (ZONE_LINE_MAX_W * 20u * 4u)

extern const unsigned short zone_font_width, zone_font_height;
extern const unsigned char zone_font_mask[];
extern const struct zone_glyph zone_glyphs[];
extern const unsigned int zone_glyph_count;

/* The line buffer lives on the native heap while the readout is shown:
 * take it before drawing, drop it when the readout hides. */
int zone_text_buffer_take(void);
void zone_text_buffer_drop(void);

/* Pen advance of text in pixels (characters without a glyph are skipped). */
unsigned int zone_text_width(const char *text);

/* 1 with the line's pixels drawn through view at (x, y), tinted to rgb
 * (0xRRGGBB); 0 for a null view, an empty line or a line wider than
 * ZONE_LINE_MAX_W. */
int zone_text_image(const struct FM_FocusDistanceView *view, int x, int y, const char *text,
                    unsigned int rgb);

/* The glyph of ch in the sheet, or null. */
const struct zone_glyph *zone_font_glyph(char ch);

#endif
