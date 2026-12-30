/* lib/halation's glow light (glow.c) with its compositor, on small pictures. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "x70_halation_glow.h"
#include "x70_halation_light.h"

enum { WIDTH = 960, HEIGHT = 640, STRIDE = WIDTH * 2, CELLS = 40 * 27, COLUMNS = 48 };
static _Alignas(64) unsigned char before[STRIDE * HEIGHT], after[STRIDE * HEIGHT];
static _Alignas(64) unsigned short planes[4][CELLS + 64];
static _Alignas(64) unsigned int columns[COLUMNS];
static _Alignas(64) struct x70_halo_tables tables;
static const struct x70_halo_workspace workspace = {
    {planes[0], planes[1], planes[2], planes[3]}, CELLS, columns, COLUMNS};
static const struct x70_halo_raster raster = {after, WIDTH, HEIGHT, STRIDE};

static void fill(int y, int cb, int cr)
{
    for (unsigned int i = 0; i < sizeof before; i += 4) {
        before[i] = before[i + 1] = (unsigned char)y;
        before[i + 2] = (unsigned char)cb;
        before[i + 3] = (unsigned char)cr;
    }
}

/* A square light of `side` pixels in the middle. */
static void light(int side, int y, int cb, int cr)
{
    for (int row = (HEIGHT - side) / 2; row < (HEIGHT + side) / 2; ++row)
        for (int x = (WIDTH - side) / 2; x < (WIDTH + side) / 2; x += 2) {
            unsigned char *p = before + row * STRIDE + x * 2;
            p[0] = p[1] = (unsigned char)y;
            p[2] = (unsigned char)cb;
            p[3] = (unsigned char)cr;
        }
}

/* The glow of one shot; `band` rows a call. Returns the lit cells. */
static int shoot(unsigned int strength, unsigned int color, unsigned int size, unsigned int band)
{
    struct x70_halo_glow glow;
    int lit = 0;
    memcpy(after, before, sizeof after);
    assert(!x70_halo_glow_prepare(&tables));
    assert(!x70_halo_glow_begin(&glow, &raster, &tables, &workspace, strength, color, size));
    for (unsigned int y = 0; y < HEIGHT; y += band)
        x70_halo_glow_rows(&glow, &raster, &workspace, y, y + band < HEIGHT ? y + band : HEIGHT);
    for (unsigned int step = 0; step < X70_HALO_GLOW_MASK_STEPS; ++step)
        if (!(lit = x70_halo_glow_mask(&glow, &workspace, step)))
            return 0;
    assert(x70_halo_composite(&raster, &tables, &workspace, 0, glow.rows + 1u) > 0);
    return lit;
}

/* Luma, Cb or Cr added `distance` pixels right of the middle (channel 0, 2 or 3), the mean over a small patch. */
static int added(int distance, int channel)
{
    int sum = 0;
    for (int row = HEIGHT / 2 - 8; row < HEIGHT / 2 + 8; ++row)
        for (int x = WIDTH / 2 + distance; x < WIDTH / 2 + distance + 16; x += 2) {
            const int at = row * STRIDE + x * 2 + channel;
            sum += after[at] - before[at];
        }
    return sum;
}

int main(void)
{
    static unsigned char whole[sizeof after];
    struct x70_halo_glow glow;
    unsigned int color, size, strength;

    /* Nothing bright: no light, whatever the look. */
    fill(150, 128, 128);
    for (color = 0; color < X70_HALO_ALL_COLORS; ++color)
        assert(!shoot(X70_HALO_STRONG, color, X70_HALO_SIZE_ULTRA, 16));
    assert(!memcmp(before, after, sizeof after));

    /* A white light: every look glows, a stronger one more, a larger one further; rows may come in any bands. */
    fill(30, 128, 128);
    light(96, 255, 128, 128);
    for (color = 0; color < X70_HALO_ALL_COLORS; ++color) {
        int last = 0;
        for (strength = X70_HALO_WEAK; strength <= X70_HALO_STRONG; ++strength) {
            assert(shoot(strength, color, X70_HALO_SIZE_MEDIUM, 16) > 0);
            assert(added(80, 0) > last);
            last = added(80, 0);
        }
        memcpy(whole, after, sizeof whole);
        assert(shoot(X70_HALO_ULTRA, color, X70_HALO_SIZE_MEDIUM, HEIGHT) > 0);     /* ULTRA develops as STRONG */
        assert(!memcmp(whole, after, sizeof whole));
        last = -1;
        for (size = 0; size < X70_HALO_ALL_SIZES; ++size) {
            assert(shoot(X70_HALO_STRONG, color, size, 16) > 0);
            assert(added(240, 0) > last);
            last = added(240, 0);
        }
    }
    shoot(X70_HALO_STRONG, X70_HALO_NEUTRAL, X70_HALO_SIZE_MEDIUM, 16);
    assert(!added(80, 2) && !added(80, 3));
    shoot(X70_HALO_STRONG, X70_HALO_RED, X70_HALO_SIZE_MEDIUM, 16);
    assert(added(80, 2) < 0 && added(80, 3) > 0);

    /* A blue light that does not clip (luma 100): SOURCE glows blue, the other looks do not see it. */
    fill(30, 128, 128);
    light(96, 100, 210, 100);
    assert(!shoot(X70_HALO_STRONG, X70_HALO_WARM, X70_HALO_SIZE_MEDIUM, 16));
    assert(shoot(X70_HALO_STRONG, X70_HALO_SOURCE, X70_HALO_SIZE_MEDIUM, 16) > 0);
    assert(added(80, 0) > 0 && added(80, 2) > 0 && added(80, 3) < 0);

    /* As a light: the same picture through x70_halo_light_glow, which prepares once for every look. */
    {
        static unsigned int state[X70_HALO_GLOW_STATE_WORDS];
        const struct x70_halo_light *l = &x70_halo_light_glow;
        unsigned int y, step;
        int lit = 0;
        shoot(X70_HALO_STRONG, X70_HALO_SOURCE, X70_HALO_SIZE_ULTRA, 16);
        memcpy(whole, after, sizeof whole);
        memcpy(after, before, sizeof after);
        assert(l->state_words == X70_HALO_GLOW_STATE_WORDS && l->one_table && l->dark_ends && l->colors == X70_HALO_ALL_COLORS && l->sizes == X70_HALO_ALL_SIZES);
        assert(!l->prepare(&tables, X70_HALO_STRONG, X70_HALO_SOURCE, X70_HALO_SIZE_ULTRA, WIDTH));
        assert(!l->begin(state, &raster, &tables, &workspace, X70_HALO_STRONG, X70_HALO_SOURCE, X70_HALO_SIZE_ULTRA, 0));
        for (y = 0; y < HEIGHT; y += 16)
            l->rows(state, &raster, &tables, &workspace, y, y + 16, 0);
        for (step = 0; step < l->mask_steps; ++step)
            assert((lit = l->mask(state, &raster, &tables, &workspace, step)) > 0);
        assert(x70_halo_composite(&raster, &tables, &workspace, 0, ((struct x70_halo_glow *)(void *)state)->rows + 1u) > 0);
        assert(!memcmp(whole, after, sizeof whole));
    }

    /* lib/halation's own light gives SOURCE and ULTRA their nearest look: NEUTRAL and LARGE. */
    {
        struct x70_halo_config a, b;
        assert(!x70_halo_setting_config(X70_HALO_MEDIUM, X70_HALO_SOURCE, X70_HALO_SIZE_ULTRA, 4896, &a));
        assert(!x70_halo_setting_config(X70_HALO_MEDIUM, X70_HALO_NEUTRAL, X70_HALO_SIZE_LARGE, 4896, &b));
        assert(!memcmp(&a, &b, sizeof a));
        assert(x70_halo_setting_config(X70_HALO_MEDIUM, X70_HALO_ALL_COLORS, 0, 4896, &a) == -22);
        assert(x70_halo_setting_config(X70_HALO_MEDIUM, 0, X70_HALO_ALL_SIZES, 4896, &a) == -22);
    }

    /* Values it does not have. */
    assert(x70_halo_glow_begin(&glow, &raster, &tables, &workspace, X70_HALO_OFF, 0, 0) == -22);
    assert(x70_halo_glow_begin(&glow, &raster, &tables, &workspace, X70_HALO_WEAK, X70_HALO_ALL_COLORS, 0) == -22);
    assert(x70_halo_glow_begin(&glow, &raster, &tables, &workspace, X70_HALO_WEAK, 0, X70_HALO_ALL_SIZES) == -22);
    return 0;
}
