/* Host check for the row helpers of fm_crop_window.h and FM_crop_reduce_rows on packed windows:
 * heights, the in-place average for every factor, moving rows, and blanking the bars. */
#include "fm_crop_rows.h"
#include "fm_crop_window.h"
#include <assert.h>
#include <string.h>

enum { PITCH = 16, WIDTH = 16, ROWS = 32, STRIDE = PITCH * 2 };
static const unsigned int ratios[] = {125, 133, 150, 160, 180, 200};

static _Alignas(4) unsigned char plane[ROWS * STRIDE];

static int reduce(unsigned int x, unsigned int y, unsigned int width, unsigned int input,
                  unsigned int output)
{
    return FM_crop_reduce_rows(plane + y * STRIDE + x * 2, STRIDE, width, input, output);
}

int main(void)
{
    unsigned int i, row, byte;
    /* Heights: nearest row, steps of 8 for a main picture, never longer than the window. */
    assert(FM_crop_reduced_height(4160, 200, 1) == 2080);
    assert(FM_crop_reduced_height(2944, 133, 1) == 2216);
    assert(FM_crop_reduced_height(213, 200, 0) == 107);
    assert(FM_crop_reduced_height(4160, 100, 1) == 0 && FM_crop_reduced_height(4160, 0, 1) == 0);
    for (i = 0; i < sizeof ratios / sizeof ratios[0]; i++) {
        unsigned int h = FM_crop_reduced_height(4160, ratios[i], 1);
        assert(h && h < 4160 && h % 8 == 0);
        assert(FM_crop_reduced_height(2080, ratios[i], 1) % 8 == 0);
    }
    /* A uniform plane stays uniform whatever the factor. */
    for (i = 0; i < sizeof ratios / sizeof ratios[0]; i++) {
        unsigned int out = FM_crop_reduced_height(ROWS, ratios[i], 0);
        memset(plane, 0x55, sizeof plane);
        assert(reduce(0, 0, WIDTH, ROWS, out));
        for (row = 0; row < out; row++)
            for (byte = 0; byte < WIDTH * 2; byte++) assert(plane[row * STRIDE + byte] == 0x55);
    }
    /* 2.00X over a ramp: output row n is the mean of input rows 2n and 2n + 1. */
    for (row = 0; row < ROWS; row++) memset(plane + row * STRIDE, row * 8, STRIDE);
    assert(reduce(0, 0, WIDTH, ROWS, ROWS / 2));
    for (row = 0; row < ROWS / 2; row++) assert(plane[row * STRIDE] == (unsigned char)(row * 16 + 4));
    /* A window at an offset leaves the rows around it, and a window in x its neighbors. */
    memset(plane, 0x11, sizeof plane);
    for (row = 8; row < 24; row++) memset(plane + row * STRIDE + 8, 0x80, 16);
    assert(reduce(4, 8, 8, 16, 8));
    for (row = 0; row < 8; row++) assert(plane[row * STRIDE] == 0x11);
    assert(plane[8 * STRIDE + 8] == 0x80 && plane[8 * STRIDE + 7] == 0x11 && plane[8 * STRIDE + 24] == 0x11);
    assert(plane[16 * STRIDE + 8] == 0x11 || plane[16 * STRIDE + 8] == 0x80);
    /* More rows per output row than supported, or an odd width: refused, plane untouched. */
    memset(plane, 0x22, sizeof plane);
    assert(!reduce(0, 0, WIDTH, ROWS, 4) && plane[0] == 0x22);
    assert(!reduce(0, 0, WIDTH, ROWS, 0));
    assert(!reduce(0, 0, WIDTH - 1, ROWS, ROWS / 2) && plane[0] == 0x22);

    /* Moving rows: down and up, overlapping, only the window's columns. */
    for (i = 0; i < sizeof plane; i++) plane[i] = (unsigned char)(i * 7 + i / STRIDE);
    {
        unsigned char before[sizeof plane];
        memcpy(before, plane, sizeof plane);
        FM_crop_move_rows(plane, PITCH, 2, 4, 6, 8, 12);
        for (row = 0; row < ROWS; row++)
            for (byte = 0; byte < STRIDE; byte++) {
                int inside = row >= 6 && row < 18 && byte >= 4 && byte < 20;
                assert(plane[row * STRIDE + byte] ==
                       (inside ? before[(row - 2) * STRIDE + byte] : before[row * STRIDE + byte]));
            }
        memcpy(plane, before, sizeof plane);
        FM_crop_move_rows(plane, PITCH, 2, 6, 4, 8, 12);
        for (row = 4; row < 16; row++)
            for (byte = 4; byte < 20; byte++)
                assert(plane[row * STRIDE + byte] == before[(row + 2) * STRIDE + byte]);
        memcpy(plane, before, sizeof plane);
        FM_crop_move_rows(plane, PITCH, 2, 5, 5, 8, 12);
        assert(!memcmp(plane, before, sizeof plane));
    }
    /* Bars: everything outside the window is Y 0 and C 128 in the plane's byte order. */
    {
        static const unsigned int orders[] = {0x03020100u, 0x03010200u, 0x02000301u};
        unsigned int o;
        for (o = 0; o < 3; o++) {
            unsigned int order = orders[o];
            memset(plane, 0x77, sizeof plane);
            FM_crop_clear_bars(plane, PITCH, PITCH, ROWS, 4, 8, 8, 16, order);
            for (row = 0; row < ROWS; row++)
                for (i = 0; i < PITCH; i += 2) {
                    int inside = row >= 8 && row < 24 && i >= 4 && i + 2 <= 12;
                    unsigned char *pair = plane + row * STRIDE + i * 2;
                    for (byte = 0; byte < 4; byte++) {
                        unsigned int at = (order >> (byte * 8)) & 0xff;
                        assert(pair[at] == (inside ? 0x77 : byte < 2 ? 0 : 128));
                    }
                }
        }
    }
    return 0;
}
