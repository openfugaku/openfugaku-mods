/* Status stamp for camera timing runs: hex lines drawn into the primary
 * plane's luma, top left, after grain and before the encoder reads it.
 * 3 x 5 digit cells scaled by GRAIN_STATUS_SCALE; luma 235 on a 16 box.
 * Writes go through the uncached alias, so the image engine sees them. */
#include "x70mod.h"
#include "x70_grain.h"
#include "gen/grain_target.generated.h"

#define GRAIN_STATUS_SCALE 12u
#define GRAIN_STATUS_LEFT 64u
#define GRAIN_STATUS_TOP 160u  /* below the 64 rows the probe checksums */
/* Rows of each hex digit, three bits per row, most significant bit left. */
static const unsigned char grain_status_font[16][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7},
    {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1},
    {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}, {7, 5, 7, 5, 5}, {6, 5, 6, 5, 6},
    {7, 4, 4, 4, 7}, {6, 5, 5, 5, 6}, {7, 4, 7, 4, 7}, {7, 4, 7, 4, 4},
};

static void fill(unsigned int plane, unsigned int pitch, unsigned int x, unsigned int y,
                 unsigned int width, unsigned int height, unsigned char luma)
{
    unsigned int row, column;
    for (row = y; row < y + height; ++row) {
        volatile unsigned char *line = (volatile unsigned char *)((plane | GRAIN_UNCACHED_ALIAS) + row * pitch);
        /* Luma bytes are 0 and 1 of each Y0 Y1 Cb Cr group. */
        for (column = x; column < x + width; ++column)
            line[(column & ~1u) * 2u + (column & 1u)] = luma;
    }
}

/* One line of eight hex digits of value, at text row line. */
static void draw_hex(unsigned int plane, unsigned int pitch, unsigned int line, unsigned int value)
{
    unsigned int digit, row, bit;
    unsigned int y = GRAIN_STATUS_TOP + line * 7u * GRAIN_STATUS_SCALE;
    for (digit = 0; digit < 8; ++digit) {
        unsigned int glyph = value >> (28u - 4u * digit) & 15u;
        unsigned int x = GRAIN_STATUS_LEFT + digit * 4u * GRAIN_STATUS_SCALE;
        for (row = 0; row < 5; ++row)
            for (bit = 0; bit < 3; ++bit)
                if (grain_status_font[glyph][row] >> (2u - bit) & 1u)
                    fill(plane, pitch, x + bit * GRAIN_STATUS_SCALE, y + row * GRAIN_STATUS_SCALE,
                         GRAIN_STATUS_SCALE, GRAIN_STATUS_SCALE, 235);
    }
}

void x70_grain_status_stamp(unsigned int plane, unsigned int pitch, const unsigned int *values, unsigned int count)
{
    unsigned int line;
    fill(plane, pitch, GRAIN_STATUS_LEFT - GRAIN_STATUS_SCALE, GRAIN_STATUS_TOP - GRAIN_STATUS_SCALE,
         34u * GRAIN_STATUS_SCALE, (7u * count + 1u) * GRAIN_STATUS_SCALE, 16);
    for (line = 0; line < count; ++line)
        draw_hex(plane, pitch, line, values[line]);
}
