/* xpp_gl_lazy_backing_band writes the words of eight xpp_gl_lazy_backing_row_span calls, and nothing else.
 * Both raise every alpha to 0xff, except in a frame that keeps it (a page over the live image). */
#include "xpp_gl_session.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = XP4_GL_FRAME_WIDTH, HEIGHT = XP4_GL_FRAME_HEIGHT, STORAGE = XP4_GL_PIXMAP_WIDTH, STRIDE = STORAGE + 5 };
/* The stock table's order: 2x2 blocks in Z order. */
const unsigned int xpp_texture_tiled_4x4_lookup[16] = {0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15};
void xpp_gl_lazy_backing_row_span(unsigned int row, unsigned int *line, unsigned int x0, unsigned int x1);
void xpp_gl_lazy_backing_band(unsigned int band, unsigned int *lines, unsigned int stride,
                              unsigned int x0, unsigned int x1);
void xpp_gl_lazy_backing_keep_alpha(unsigned int keep);

static unsigned int texels[STORAGE * HEIGHT], rows[STRIDE * 8], band_rows[STRIDE * 8];
static unsigned int state = 0x2545f491u;

static unsigned int next(void)
{
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

static void compare(unsigned int band, unsigned int x0, unsigned int x1)
{
    unsigned int row;
    memset(rows, 0xdb, sizeof rows);
    memset(band_rows, 0xdb, sizeof band_rows);
    for (row = 0; row < 8u; ++row) xpp_gl_lazy_backing_row_span(band * 8u + row, rows + row * STRIDE, x0, x1);
    xpp_gl_lazy_backing_band(band, band_rows, STRIDE, x0, x1);
    assert(!memcmp(rows, band_rows, sizeof rows));
}

/* Every texel of a frame of one alpha and full premultiplied red arrives as straight red with `want`. */
static void alpha_is(unsigned int alpha, unsigned int want)
{
    unsigned int i;
    for (i = 0; i < STORAGE * HEIGHT; ++i) texels[i] = alpha << 24 | alpha;
    memset(band_rows, 0, sizeof band_rows);
    xpp_gl_lazy_backing_band(5, band_rows, STRIDE, 0, WIDTH);
    for (i = 0; i < WIDTH; ++i) assert(band_rows[i] == ((alpha ? 0xff000000u : 0u) | want));
}

int main(void)
{
    struct xpp_gl_backing backing = {
        .cpu = (unsigned char *)texels, .width = STORAGE, .height = HEIGHT, .bpp = 4, .layout = 0xb};
    unsigned int stub, i, band;
    /* Mostly opaque, as a menu page is; one texel in 97 has a random alpha. */
    for (i = 0; i < STORAGE * HEIGHT; ++i) texels[i] = next() << 8 | (next() % 97u ? 255u : next() & 255u);
    assert(!xpp_gl_backing_copy_stock_opaque(&backing, 0, 0, WIDTH, HEIGHT, &stub, WIDTH));
    for (band = 0; band < HEIGHT / 8u; ++band) compare(band, 0, WIDTH);
    compare(3, 0, 4);
    compare(3, WIDTH - 4, WIDTH);
    compare(3, 16, 16);
    compare(3, WIDTH, WIDTH + 40);
    for (i = 0; i < 2000u; ++i) {
        unsigned int x0 = next() % WIDTH, x1 = x0 + next() % (WIDTH + 9u - x0);
        compare(next() % (HEIGHT / 8u), x0, x1);
    }
    xpp_gl_lazy_backing_keep_alpha(1);
    for (band = 0; band < HEIGHT / 8u; ++band) compare(band, 0, WIDTH);
    alpha_is(0, 0);
    alpha_is(0x40, 0x40);
    alpha_is(255, 255);
    xpp_gl_lazy_backing_keep_alpha(0);
    alpha_is(0, 255);
    alpha_is(0x40, 255);
    return 0;
}
