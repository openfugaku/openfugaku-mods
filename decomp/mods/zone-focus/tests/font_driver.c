/* Print one composited readout line: header, then the line's A,B,G,R pixels.
 * test_font.py compares them with the tinted sheet the build used to bake in. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zone_font.h"

static unsigned char out[ZONE_LINE_MAX_W * 20u * 4u];

/* The line buffer's heap: the card's provider is memory/xpp/native-heap; this
 * driver only needs one block of the size the compositor asks for. */
static unsigned char heap[ZONE_LINE_BYTES];
void *x70_malloc(unsigned int bytes)
{
    return bytes <= sizeof heap ? heap : 0;
}
void x70_free(void *block)
{
    (void)block;
}
static unsigned int out_w, out_h, out_stride;

static void image(void *context, int x, int y, const void *pixels, unsigned int width,
                  unsigned int height, unsigned int stride)
{
    (void)context;
    (void)x;
    (void)y;
    out_w = width;
    out_h = height;
    out_stride = stride;
    memcpy(out, pixels, (size_t)stride * height * 4u);
}

static const struct FM_FocusDistanceView view = {image, 0, 0, 0};

int main(int argc, char **argv)
{
    unsigned int rgb = argc > 2 ? (unsigned int)strtoul(argv[2], 0, 16) : 0xfafafau;
    int ok;
    if (argc < 2) return 2;
    if (!zone_text_buffer_take()) return 3;
    ok = zone_text_image(&view, 0, 0, argv[1], rgb);
    zone_text_buffer_drop();
    printf("%d %u %u %u %u\n", ok, out_w, out_h, out_stride, zone_text_width(argv[1]));
    if (ok) fwrite(out, 1, (size_t)out_stride * out_h * 4u, stdout);
    return ok ? 0 : 1;
}
