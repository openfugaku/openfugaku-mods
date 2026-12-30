#include "fm_matte_inset.h"

#include <assert.h>
#include <math.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 480, PITCH = 2 * WIDTH + 12 };
static _Alignas(8) uint8_t original[PITCH * HEIGHT], plane[PITCH * HEIGHT];
static uint64_t work[2048];

/* Independent reference on three planar channels of the untouched input: rows weighted in 1/256, columns in 1/32767. */
static double channel(struct FM_crop_layout g, unsigned int x, unsigned int y, unsigned int c)
{
    unsigned int last_x = g.picture.width / (c ? 2 : 1) - 1, last_y = g.picture.height - 1;
    x = g.picture.left / (c ? 2 : 1) + (x < last_x ? x : last_x);
    y = g.picture.top + (y < last_y ? y : last_y);
    return original[y * PITCH + (c ? x * 4 + c + 1 : x / 2 * 4 + x % 2)];
}

static double position(unsigned int at, unsigned int out, unsigned int in)
{
    double centre = floor((2.0 * at + 1) * in * 65536 / (2.0 * out)) / 65536 - 0.5;
    return centre > 0 ? centre : 0;
}

static unsigned int expected(struct FM_crop_layout g, unsigned int x, unsigned int y, unsigned int c)
{
    unsigned int part = c ? 2 : 1;
    double u = position((x - g.photo.left) / part, g.photo.width / part, g.picture.width / part);
    double v = position(y - g.photo.top, g.photo.height, g.picture.height);
    unsigned int ix = (unsigned int)u, iy = (unsigned int)v;
    double fx = floor((u - ix) * 32768) / 32767, fy = floor((v - iy) * 256 + 0.5) / 256;
    double a = channel(g, ix, iy, c) * (1 - fy) + channel(g, ix, iy + 1, c) * fy;
    double b = channel(g, ix + 1, iy, c) * (1 - fy) + channel(g, ix + 1, iy + 1, c) * fy;
    return (unsigned int)floor(a * (1 - fx) + b * fx + 0.5);
}

static void verify(struct FM_crop_layout g, uint8_t color)
{
    memcpy(plane, original, sizeof plane);
    struct FM_MatteInset inset;
    assert(FM_Matte_insetPlan(g, &FM_Matte_bilinear, &inset) && FM_Matte_insetScratch(&inset) <= sizeof work);
    assert(FM_Matte_inset(plane, sizeof plane, PITCH, g, &FM_Matte_bilinear, color, work, FM_Matte_insetScratch(&inset)));
    for (unsigned int y = 0; y < HEIGHT; ++y) {
        for (unsigned int i = 0; i < PITCH; ++i) {
            unsigned int x = (i / 4) * 2 + (i % 4 == 1);
            unsigned int c = i % 4 >= 2 ? i % 4 - 1 : 0;
            unsigned int at = PITCH * y + i;
            unsigned int value = original[at], slack = 0;
            if (x - g.window.left < g.window.width && y - g.window.top < g.window.height) {
                value = c ? 128 : color;
                if (x - g.photo.left < g.photo.width && y - g.photo.top < g.photo.height) {
                    value = expected(g, x, y, c);
                    slack = 1;  /* blending two packed samples can carry 1/256 of a level into the upper one */
                }
            }
            assert(plane[at] + slack >= value && plane[at] <= value + slack);
        }
    }
}

/* lib/picture-shape/xp5/window.c: the largest picture and both stock previews, in every shape, fit its workspace of
 * 655360 bytes (the target's max_workspace), where a preview keeps its own pixels too. */
static void verify_xp5_workspace(void)
{
    enum { WIDTH_L = 7728, HEIGHT_L = 5152, WORKSPACE = 655360 };
    static const unsigned int shapes[][2] = {{0, 0}, {65, 24}, {16, 9}, {1, 1}, {4, 5}};
    static const unsigned int borders[] = {30, 60, 100}, zooms[] = {100, 140, 200};
    struct FM_MatteInset inset;
    unsigned int checked = 0;
    for (unsigned int k = 0; k < 5 * 3 * 3; ++k) {
        struct FM_crop_composition s = {shapes[k % 5][0], shapes[k % 5][1], zooms[k / 5 % 3], 100, borders[k / 15]};
        struct FM_crop_layout g, small;
        assert(FM_crop_compose(WIDTH_L, HEIGHT_L, (struct FM_crop_alignment){64, 8}, &s, &g));
        ++checked;
        assert(FM_Matte_insetPlan(g, &FM_Matte_bilinear, &inset) && FM_Matte_insetScratch(&inset) <= WORKSPACE);
        for (unsigned int width = 160; width <= 640; width *= 4) {
            unsigned int height = width * 3 / 4, active = width * 27 / 40;
            struct FM_crop_rect area = {0, (height - active) / 2, width, active};
            assert(FM_crop_preview(WIDTH_L, HEIGHT_L, g.window, area, &small.window) &&
                   FM_crop_preview(WIDTH_L, HEIGHT_L, g.picture, area, &small.picture) &&
                   FM_crop_preview(WIDTH_L, HEIGHT_L, g.photo, area, &small.photo));
            small.output_height = small.window.height;
            assert(FM_Matte_insetPlan(small, &FM_Matte_bilinear, &inset));
            assert(2 * width * height + FM_Matte_insetScratch(&inset) <= WORKSPACE);
        }
    }
    assert(checked == 45);
}

int main(void)
{
    for (size_t i = 0; i < sizeof original; ++i)
        original[i] = (uint8_t)((i * 747796405u) >> 19);
    struct FM_crop_layout g;
    const unsigned int borders[] = {30, 60, 100};
    for (unsigned int i = 0; i < 3; ++i) {
        struct FM_crop_composition s = {0, 0, 100, 100, borders[i]};
        assert(FM_crop_compose(WIDTH, HEIGHT, (struct FM_crop_alignment){2, 2}, &s, &g));
        verify(g, 255);
        s.digital_crop = 140;
        s.aspect_width = 185;
        s.aspect_height = 100;
        assert(FM_crop_compose(WIDTH, HEIGHT, (struct FM_crop_alignment){2, 2}, &s, &g));
        verify(g, 0);
    }
    verify_xp5_workspace();
    memcpy(plane, original, sizeof plane);
    struct FM_MatteInset inset;
    assert(FM_Matte_insetPlan(g, &FM_Matte_bilinear, &inset));
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH, g, &FM_Matte_bilinear, 0, work, FM_Matte_insetScratch(&inset) - 1));
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH, g, &FM_Matte_bilinear, 0, plane + 8, sizeof work));
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH, g, &FM_Matte_bilinear, 0, (uint8_t *)work + 4, sizeof work - 4));
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH + 2, g, &FM_Matte_bilinear, 0, work, sizeof work));
    assert(!FM_Matte_inset(plane + 2, sizeof plane - 2, PITCH, g, &FM_Matte_bilinear, 0, work, sizeof work));
    assert(!FM_Matte_inset(plane, sizeof plane, 0, g, &FM_Matte_bilinear, 0, work, sizeof work));
    assert(!FM_Matte_inset(plane, PITCH, PITCH, g, &FM_Matte_bilinear, 0, work, sizeof work));
    g.window.left++;
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH, g, &FM_Matte_bilinear, 0, work, sizeof work));
    g.picture.width = ~0u;
    assert(!FM_Matte_inset(plane, sizeof plane, PITCH, g, &FM_Matte_bilinear, 0, work, sizeof work));
    assert(!memcmp(plane, original, sizeof plane));
    return 0;
}
