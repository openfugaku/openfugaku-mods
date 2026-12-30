#include "fm_glyph_coverage.h"
#include <limits.h>

int FM_GlyphCoverage_hasHebrewAdvance(unsigned int code)
{
    return code == 0x05beu || (code < 0x0591u || code > 0x05c7u) ||
        code == 0x05c0u || code == 0x05c6u;
}

/* Keep the row conversion separate from font setup to avoid spilling its
 * palette pointer inside the pixel loop with the firmware compiler. */
__attribute__((noinline)) int FM_GlyphCoverage_copyAlpha(
    const unsigned char *source, unsigned char *destination,
    unsigned int width, unsigned int height, unsigned int stride)
{
    /* ov48b_blend_glyph's white-on-black ramp: the last entry is an
     * endpoint, while intermediate coverage uses division by 16. */
    static const unsigned char alpha[16] = {
        0, 15, 31, 47, 63, 79, 95, 111,
        127, 143, 159, 175, 191, 207, 223, 255,
    };
    unsigned int row, column;
    for (row = 0; row < height; ++row) {
        for (column = 0; column < width; ++column) {
            unsigned int coverage = source[column];
            /* Bytes outside the stock coverage ramp are transparent. */
            destination[column] = coverage <= 15u ? alpha[coverage] : 0;
        }
        source += stride;
        destination += width;
    }
    return 0;
}

int FM_GlyphCoverage_inkBounds(const unsigned char *source, unsigned int width,
                           unsigned int height, unsigned int stride,
                           unsigned int *left, unsigned int *top,
                           unsigned int *ink_width, unsigned int *ink_height)
{
    unsigned int row, column, min_x = width, min_y = height;
    unsigned int max_x = 0, max_y = 0, found = 0;

    for (row = 0; row < height; ++row) {
        for (column = 0; column < width; ++column) {
            unsigned int coverage = source[column];
            if (!coverage || coverage > 15u) continue;
            if (column < min_x) min_x = column;
            if (column > max_x) max_x = column;
            if (row < min_y) min_y = row;
            if (row > max_y) max_y = row;
            found = 1;
        }
        source += stride;
    }
    if (!found) return -1;

    *left = min_x;
    *top = min_y;
    *ink_width = max_x - min_x + 1u;
    *ink_height = max_y - min_y + 1u;
    return 0;
}

/* FONT_ICON's pictograms are bitmaps from a size table, drawn into stock's
 * 640-unit overlay that the 720-pixel LCD shows 9/8 as wide
 * (ov48b_transform_geometry). They keep those proportions here, like stock's
 * vector artwork (lib/vectors); Focal's text keeps its own. The byte glyph
 * page 0xe100..0xe1ff holds text characters, not pictograms
 * (focalized-ui/assets/resources-x70-110.json, encoding). */
#define STOCK_UNITS 640u
#define LCD_WIDTH 720u

int FM_GlyphCoverage_isPictogram(unsigned int code)
{
    return code >= 0xe000u && code <= 0xf8ffu && (code < 0xe100u || code > 0xe1ffu);
}

static unsigned int lcd_width(unsigned int width)
{
    return (width * LCD_WIDTH + STOCK_UNITS / 2u) /
           STOCK_UNITS;
}

/* Stretch the cell's coverage across lcd_width columns in place, sampling
 * each column's center linearly. Rows are rewritten last to first: a wider
 * row r starts at or after the end of source row r - 1. */
__attribute__((noinline)) int FM_GlyphCoverage_stretchToLCD(struct x70_glyph_bitmap *cell)
{
    unsigned char row[X70_GLYPHS_PAGE];
    unsigned int width = cell->width, height = cell->height, wide, y, x;
    unsigned int advance = lcd_width(cell->advance / X70_GLYPH_SUBPIXEL);
    if (!width || !height) {
        cell->advance = advance * X70_GLYPH_SUBPIXEL;
        return 0;
    }
    wide = lcd_width(width);
    if (wide > X70_GLYPHS_PAGE - 2u || wide * height > X70_GLYPHS_SCRATCH_BYTES ||
        advance > UCHAR_MAX) return -1;
    for (y = height; y--;) {
        const unsigned char *source = cell->alpha + y * width;
        for (x = 0; x < wide; ++x) {
            /* Source coordinate of the column center, in 256ths. */
            int position = (int)(((2u * x + 1u) * width * 256u) / (2u * wide)) - 128;
            unsigned int index, fraction, left, right;
            if (position < 0) position = 0;
            index = (unsigned int)position >> 8;
            fraction = (unsigned int)position & 255u;
            left = source[index < width ? index : width - 1u];
            right = source[index + 1u < width ? index + 1u : width - 1u];
            row[x] = (unsigned char)((left * (256u - fraction) + right * fraction + 128u) >> 8);
        }
        for (x = 0; x < wide; ++x) cell->alpha[y * wide + x] = row[x];
    }
    cell->width = wide;
    cell->left = cell->left < 0 ? -(int)lcd_width((unsigned int)-cell->left) :
        (int)lcd_width((unsigned int)cell->left);
    cell->advance = advance * X70_GLYPH_SUBPIXEL;
    return 0;
}
