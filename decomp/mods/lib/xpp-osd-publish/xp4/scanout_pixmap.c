/* lib/xpp-osd-publish scanout where the display scans stock's own pixmap (X-T3 5.11, X-T30 2.01,
 * X-E4 2.01):
 * the shared painter (publish.c) paints every frame into it, and nothing else holds a copy. */
#include "xp4_internal.h"

void xpp_osd_publish_scanout_note_rows(unsigned int top, unsigned int bottom)
{
    (void)top;
    (void)bottom;
}

void xpp_osd_publish_scanout_note_columns(unsigned int left, unsigned int right)
{
    (void)left;
    (void)right;
}

void xpp_osd_publish_scanout_invalidate(void) {}

int xpp_osd_publish_scanout_available(void) { return 1; }

void xpp_osd_publish_scanout_activate(unsigned int active)
{
    (void)active;
}

int xpp_osd_publish_scanout_replace(unsigned int display, unsigned int lazy, unsigned int *pixels,
                                    unsigned int width, unsigned int height, unsigned int stride)
{
    (void)display;
    (void)lazy;
    (void)pixels;
    (void)width;
    (void)height;
    (void)stride;
    return 0;
}

void xpp_osd_publish_scanout_copied(unsigned int mode, unsigned int key)
{
    (void)mode;
    (void)key;
}

/* Frames are painted at the present (publish.c), not at the commit. */
void xpp_osd_publish_commit_frame(unsigned int sequence)
{
    (void)sequence;
}
