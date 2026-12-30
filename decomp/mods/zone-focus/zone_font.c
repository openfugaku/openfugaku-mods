/* The readout's line: glyph coverage from zone_font_mask[] composited into an
 * A,B,G,R buffer in the requested ink (zone_font.h). One buffer per line,
 * because the stock OSD object keeps the pixel pointer until its pass draws it.
 *
 * The buffer is taken from the shared native heap only while the readout is
 * shown: the data region has no room for 16 KB and a writable buffer does
 * not belong in the executable region either. zone.c takes and returns it
 * outside a drawing (zone_text_buffer_take/drop); a render pass that finds no
 * buffer draws no text until the next frame. */
#include "zone_font.h"
#include "fm_lifetime_heap.h"
#include <string.h>

/* Straight alpha, as the sheet's pixels were: A = coverage, B, G, R = ink. */
static unsigned char *zone_line;

_Static_assert(ZONE_LINE_BYTES % (20u * 4u) == 0u, "whole rows");


/* Outside a drawing: 1 when the buffer is available (taken now or already held). */
int zone_text_buffer_take(void)
{
    if (!zone_line) zone_line = (unsigned char *)x70_malloc(ZONE_LINE_BYTES);
    return zone_line != 0;
}

/* Outside a drawing: give the block back; a render pass then draws no text. */
void zone_text_buffer_drop(void)
{
    if (!zone_line) return;
    x70_free(zone_line);
    zone_line = 0;
}

const struct zone_glyph *zone_font_glyph(char ch)
{
    unsigned int i;
    for (i = 0; i < zone_glyph_count; ++i)
        if ((char)zone_glyphs[i].ch == ch) return &zone_glyphs[i];
    return 0;
}

unsigned int zone_text_width(const char *text)
{
    unsigned int pen = 0;
    if (!text) return 0;
    for (; *text; ++text) {
        const struct zone_glyph *glyph = zone_font_glyph(*text);
        if (glyph) pen += glyph->advance;
    }
    return pen;
}

int zone_text_image(const struct FM_FocusDistanceView *view, int x, int y, const char *text,
                    unsigned int rgb)
{
    unsigned int pen = 0, width = 0;
    unsigned char blue = (unsigned char)rgb, green = (unsigned char)(rgb >> 8),
                  red = (unsigned char)(rgb >> 16);

    if (!view || !view->image || !text || !*text || !zone_line) return 0;
    if (zone_text_width(text) + 20u > ZONE_LINE_MAX_W) return 0;
    memset(zone_line, 0, ZONE_LINE_BYTES);
    for (; *text; ++text) {
        const struct zone_glyph *glyph = zone_font_glyph(*text);
        unsigned int row;
        if (!glyph) continue;
        for (row = 0; row < zone_font_height; ++row) {
            unsigned int column;
            const unsigned char *source = zone_font_mask + row * zone_font_width + glyph->x;
            unsigned char *destination = zone_line + (row * ZONE_LINE_MAX_W + pen) * 4u;
            for (column = 0; column < glyph->width; ++column) {
                unsigned int coverage = source[column];
                unsigned char *pixel = destination + column * 4u;
                if (coverage > pixel[0]) {
                    pixel[0] = (unsigned char)coverage;
                    pixel[1] = blue;
                    pixel[2] = green;
                    pixel[3] = red;
                }
            }
        }
        pen += glyph->advance;
        if (pen + glyph->width > width) width = pen + glyph->width;
    }
    if (!width) return 0;
    if (width > ZONE_LINE_MAX_W) width = ZONE_LINE_MAX_W;
    view->image(view->context, x, y, zone_line, width, zone_font_height, ZONE_LINE_MAX_W);
    return 1;
}
