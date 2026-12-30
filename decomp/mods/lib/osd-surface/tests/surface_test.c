/* The contract of a painted frame: no write lands outside the visible
 * rectangle, whatever the caller asks for, and an unusable frame is left
 * alone. */
#include "fm_osd_surface.h"

#include <assert.h>
#include <string.h>

enum { WIDTH = 23, HEIGHT = 11, PITCH = 29, GUARD = 3, ROWS = HEIGHT + 2 * GUARD };
static unsigned int memory[ROWS * PITCH];
static const unsigned int UNTOUCHED = 0x11223344u, INK = 0xffffffffu;

static struct FM_OsdSurface frame(void)
{
    unsigned int i;
    for (i = 0; i < ROWS * PITCH; i++) memory[i] = UNTOUCHED;
    return (struct FM_OsdSurface){memory + GUARD * PITCH, WIDTH, HEIGHT, PITCH};
}

/* Every word is INK inside the expected rectangle and untouched elsewhere,
 * the rows above and below the frame and the padding of each row included. */
static void expect(int left, int top, int right, int bottom)
{
    int row, column;
    for (row = -GUARD; row < HEIGHT + GUARD; row++)
        for (column = 0; column < PITCH; column++) {
            int inside = row >= top && row < bottom && column >= left && column < right;
            assert(memory[(row + GUARD) * PITCH + column] == (inside ? INK : UNTOUCHED));
        }
}

static void fills_are_clipped(void)
{
    struct FM_OsdSurface surface = frame();
    FM_OsdSurface_fill(&surface, 2, 3, 5, 4, INK);
    expect(2, 3, 7, 7);
    surface = frame();
    FM_OsdSurface_fill(&surface, -4, -2, 9, 5, INK);
    expect(0, 0, 5, 3);
    surface = frame();
    FM_OsdSurface_fill(&surface, 20, 9, 100, 100, INK);
    expect(20, 9, WIDTH, HEIGHT);
    surface = frame();
    FM_OsdSurface_fill(&surface, -100000, -100000, 0xffffffffu, 0xffffffffu, INK);
    expect(0, 0, 0, 0);
    surface = frame();
    FM_OsdSurface_fill(&surface, -5, -5, 0xffffffffu, 0xffffffffu, INK);
    expect(0, 0, WIDTH, HEIGHT);
    surface = frame();
    FM_OsdSurface_fill(&surface, WIDTH, 0, 4, 4, INK);
    FM_OsdSurface_fill(&surface, 0, HEIGHT, 4, 4, INK);
    FM_OsdSurface_fill(&surface, 0x7fffffff, 0x7fffffff, 4, 4, INK);
    FM_OsdSurface_fill(&surface, (int)0x80000000u, (int)0x80000000u, 4, 4, INK);
    FM_OsdSurface_fill(&surface, 3, 3, 0, 4, INK);
    FM_OsdSurface_fill(&surface, 3, 3, 4, 0, INK);
    expect(0, 0, 0, 0);
}

static void an_unusable_frame_is_left_alone(void)
{
    struct FM_OsdSurface surface = frame(), broken;
    broken = surface; broken.pixels = 0;
    assert(!FM_OsdSurface_valid(&broken));
    broken = surface; broken.pitch = WIDTH - 1;
    assert(!FM_OsdSurface_valid(&broken));
    FM_OsdSurface_fill(&broken, 0, 0, WIDTH, HEIGHT, INK);
    FM_OsdSurface_cells(&broken, 0, 0, 0xffu, 8, 1, INK);
    broken = surface; broken.width = 0;
    assert(!FM_OsdSurface_valid(&broken));
    broken = surface; broken.height = FM_OSD_SURFACE_MAX_SIDE + 1;
    assert(!FM_OsdSurface_valid(&broken));
    FM_OsdSurface_fill(&broken, 0, 0, WIDTH, HEIGHT, INK);
    assert(!FM_OsdSurface_valid(0));
    FM_OsdSurface_fill(0, 0, 0, 1, 1, INK);
    expect(0, 0, 0, 0);
    assert(FM_OsdSurface_valid(&surface));
}

/* Cells against the plain definition: pixel (px, py) is written when its
 * cell's bit is set. */
static void cells_match_their_bits(void)
{
    static const unsigned int patterns[] = {0x15u, 0x1fu, 0x00u, 0x11u, 0x0eu, 0x80000001u, 0xffffffffu};
    unsigned int p, scale, count;
    int x, y;
    for (p = 0; p < sizeof patterns / sizeof patterns[0]; p++)
        for (scale = 1; scale <= 3; scale++)
            for (count = 1; count <= 32; count += count < 6 ? 1 : 13)
                for (x = -7; x <= 21; x += 7)
                    for (y = -2; y <= 10; y += 4) {
                        struct FM_OsdSurface surface = frame();
                        int row, column;
                        FM_OsdSurface_cells(&surface, x, y, patterns[p], count, scale, INK);
                        for (row = -GUARD; row < HEIGHT + GUARD; row++)
                            for (column = 0; column < PITCH; column++) {
                                int lit = 0;
                                if (row >= 0 && row < HEIGHT && column < WIDTH &&
                                    row >= y && row < y + (int)scale && column >= x &&
                                    column < x + (int)(count * scale)) {
                                    unsigned int cell = (unsigned int)(column - x) / scale;
                                    lit = (patterns[p] >> (count - 1 - cell)) & 1;
                                }
                                assert(memory[(row + GUARD) * PITCH + column] == (lit ? INK : UNTOUCHED));
                            }
                    }
    {
        struct FM_OsdSurface surface = frame();
        FM_OsdSurface_cells(&surface, 0, 0, 1, 33, 1, INK);
        FM_OsdSurface_cells(&surface, 0, 0, 1, 1, 0, INK);
        expect(0, 0, 0, 0);
    }
}

int main(void)
{
    fills_are_clipped();
    an_unusable_frame_is_left_alone();
    cells_match_their_bits();
    return 0;
}
