#include "x70_yuv_overlay_rgb565.h"

#include <assert.h>

int main(void)
{
    const unsigned char video[] = {0, 255, 128, 128, 0, 0};
    const unsigned char red[] = {255, 0, 0, 255};
    const struct x70_yuv_overlay_layer overlay = {
        .pixels = red, .stride = 4, .width = 1, .height = 1,
        .x = 1, .y = 3, .alpha = 128,
    };
    unsigned short pixels[2];
    x70_yuv_overlay_rgb565(pixels, video, sizeof video, &overlay, 1, 2, 1, 2);
    assert(pixels[0] == 0 && pixels[1] == 0xffffu);
    x70_yuv_overlay_rgb565(pixels, video, sizeof video, &overlay, 1, 2, 1, 3);
    assert(pixels[0] == 0 && pixels[1] == 0xf800u);
    return 0;
}
