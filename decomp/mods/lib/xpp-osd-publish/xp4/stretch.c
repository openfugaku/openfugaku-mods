/* lib/xpp-osd-publish on the X-Processor 4: a Focal frame stretched over a viewfinder frame of the same
 * shape, 45 to 64 across and 5 to 8 down: 720x480 on 1024x768 (X-S10) and 900x600 on 1280x960 (X-T4). Each
 * frame pixel takes the layout pixel under its top-left corner, as x70_osd_blit_stock_order does.
 * Every source row is read once. The 3 of 8 rows that repeat the row above copy the expanded row: a
 * detile and expansion per output row ran slower than top-to-bottom scanout and starved the UI task
 * (X-T4). */
#include "xpp_osd_publish.h"
#include "xp4_internal.h"

/* Output column x takes source column columns[x % 64] of the 45-pixel source block x / 64: x * 45 / 64. */
static const unsigned char columns[64] = {
    0, 0, 1, 2, 2, 3, 4, 4, 5, 6, 7, 7,
    8, 9, 9, 10, 11, 11, 12, 13, 14, 14, 15, 16,
    16, 17, 18, 18, 19, 20, 21, 21, 22, 23, 23, 24,
    25, 26, 26, 27, 28, 28, 29, 30, 30, 31, 32, 33,
    33, 34, 35, 35, 36, 37, 37, 38, 39, 40, 40, 41,
    42, 42, 43, 44
};

int xpp_osd_publish_stretch_viewfinder(unsigned int lazy, unsigned int *pixels, unsigned int width,
                                       unsigned int height, unsigned int stride)
{
    unsigned int x, y, last = ~0u;
    if (width * 45u != XP4_GL_FRAME_WIDTH * 64u || height * 5u != XP4_GL_FRAME_HEIGHT * 8u) return 0;
    /* The staging block always holds the 720x480 layout. */
    if (!lazy && XP4_GL_FRAME_WIDTH != XPP_OSD_PUBLISH_WIDTH) return 0;
    for (y = 0; y < height; ++y) {
        unsigned int row = (y * 5u) >> 3, *line = pixels + y * stride;
        const unsigned int *source = xpp_osd_publish_row;
        if (row == last) {
            xpp_osd_publish_copy_words(line, line - stride, width);
            continue;
        }
        last = row;
        if (lazy) xpp_gl_lazy_backing_row(row, xpp_osd_publish_row);
        else source = (const unsigned int *)xpp_osd_publish_staging + row * XPP_OSD_PUBLISH_WIDTH;
        for (x = 0; x < width; x += 64u, source += 45u, line += 64u) {
            unsigned int i;
            for (i = 0; i < 64u; i += 4u) {
                line[i] = source[columns[i]];
                line[i + 1u] = source[columns[i + 1u]];
                line[i + 2u] = source[columns[i + 2u]];
                line[i + 3u] = source[columns[i + 3u]];
            }
        }
    }
    return 1;
}
