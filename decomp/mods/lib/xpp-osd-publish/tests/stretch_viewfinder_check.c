/* xp4/stretch.c: a 720x480 frame on the X-S10's 1024x768 viewfinder and a 900x600 one on the X-T4's
 * 1280x960. Each frame pixel must be the layout pixel under its top-left corner, x * layout / frame and
 * y * layout / frame rounded down, the mapping lib/osd-image uses for the painters' own drawing. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "xpp_osd_publish.h"
#include "../xp4/xp4_internal.h"

int xpp_osd_publish_stretch_viewfinder(unsigned int lazy, unsigned int *pixels, unsigned int width,
                                       unsigned int height, unsigned int stride);

#define WIDTH (XP4_GL_FRAME_WIDTH * 64u / 45u)
#define HEIGHT (XP4_GL_FRAME_HEIGHT * 8u / 5u)
#define STRIDE (WIDTH + 16u)
#define UNTOUCHED 0xa5a5a5a5u

unsigned char *xpp_osd_publish_staging;
unsigned int xpp_osd_publish_row[XP4_GL_FRAME_WIDTH];
static unsigned int row_reads;

static unsigned int pixel(unsigned int x, unsigned int y) { return 0xff000000u | y << 12 | x; }
void xpp_gl_lazy_backing_row(unsigned int row, unsigned int *line)
{
    unsigned int x;
    assert(row < XP4_GL_FRAME_HEIGHT);
    ++row_reads;
    for (x = 0; x < XP4_GL_FRAME_WIDTH; ++x) line[x] = pixel(x, row);
}
void xpp_osd_publish_copy_words(unsigned int *to, const unsigned int *from, unsigned int count)
{
    memcpy(to, from, count * 4u);
}

int main(void)
{
    unsigned int *frame = malloc((HEIGHT + 1u) * STRIDE * 4u), *staged, x, y, lazy;
    assert(frame && WIDTH == TEST_VIEWFINDER_WIDTH && HEIGHT == TEST_VIEWFINDER_HEIGHT);
    staged = malloc(XP4_GL_FRAME_WIDTH * XP4_GL_FRAME_HEIGHT * 4u);
    assert(staged);
    for (y = 0; y < XP4_GL_FRAME_HEIGHT; ++y)
        for (x = 0; x < XP4_GL_FRAME_WIDTH; ++x) staged[y * XP4_GL_FRAME_WIDTH + x] = pixel(x, y);
    for (lazy = 0; lazy < 2; ++lazy) {
        /* The recorded backing must not be read for a staged frame, nor the staging block for a lazy one. */
        xpp_osd_publish_staging = lazy ? 0 : (unsigned char *)staged;
        /* The staging block is 720x480 on every body, so the X-T4 leaves such a frame to the shared painter. */
        if (!lazy && XP4_GL_FRAME_WIDTH != XPP_OSD_PUBLISH_WIDTH) {
            assert(!xpp_osd_publish_stretch_viewfinder(0, frame, WIDTH, HEIGHT, STRIDE));
            continue;
        }
        row_reads = 0;
        memset(frame, UNTOUCHED & 0xffu, (HEIGHT + 1u) * STRIDE * 4u);
        assert(xpp_osd_publish_stretch_viewfinder(lazy, frame, WIDTH, HEIGHT, STRIDE) == 1);
        assert(row_reads == (lazy ? XP4_GL_FRAME_HEIGHT : 0u));
        for (y = 0; y <= HEIGHT; ++y)
            for (x = 0; x < STRIDE; ++x)
                assert(frame[y * STRIDE + x] == (y < HEIGHT && x < WIDTH ?
                       pixel(x * XP4_GL_FRAME_WIDTH / WIDTH, y * XP4_GL_FRAME_HEIGHT / HEIGHT) : UNTOUCHED));
    }
    /* A frame of another shape is the caller's, and stays as it was. */
    memset(frame, UNTOUCHED & 0xffu, STRIDE * 4u);
    assert(!xpp_osd_publish_stretch_viewfinder(1, frame, 1152u, HEIGHT, STRIDE));
    assert(!xpp_osd_publish_stretch_viewfinder(1, frame, WIDTH, HEIGHT - 8u, STRIDE));
    for (x = 0; x < STRIDE; ++x) assert(frame[x] == UNTOUCHED);
    free(staged);
    free(frame);
    return 0;
}
