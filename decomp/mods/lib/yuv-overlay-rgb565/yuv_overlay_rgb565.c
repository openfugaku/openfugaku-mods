#include <stdint.h>
#include "x70_yuv_overlay_rgb565.h"
#include "fm_color.h"

static unsigned int blend(unsigned int foreground, unsigned int alpha,
                          unsigned int global_alpha, unsigned int background)
{
    unsigned int numerator = alpha * global_alpha, denominator = 255 * 128;
    return (foreground * numerator + background * (denominator - numerator) +
            denominator / 2) / denominator;
}

static unsigned short pixel(unsigned int y, unsigned int cb, unsigned int cr,
                            const struct x70_yuv_overlay_layer *layers,
                            unsigned int layer_count, unsigned int x, unsigned int y_position)
{
    struct fm_color_rgb8 converted = fm_color_ycbcr_to_rgb601(y, cb, cr);
    unsigned int red = converted.red, green = converted.green, blue = converted.blue;
    unsigned int i;
    for (i = 0; i < layer_count; ++i) {
        const struct x70_yuv_overlay_layer *layer = &layers[i];
        const unsigned char *overlay;
        if (x < layer->x || y_position < layer->y ||
            x - layer->x >= layer->width || y_position - layer->y >= layer->height)
            continue;
        overlay = layer->pixels + (y_position - layer->y) * layer->stride +
                  (x - layer->x) * 4;
        red = blend(overlay[3], overlay[0], layer->alpha, red);
        green = blend(overlay[2], overlay[0], layer->alpha, green);
        blue = blend(overlay[1], overlay[0], layer->alpha, blue);
    }
    return (unsigned short)(((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3));
}

void x70_yuv_overlay_rgb565(unsigned short *destination,
        const unsigned char *video,unsigned int video_stride,
        const struct x70_yuv_overlay_layer *layers,unsigned int layer_count,
        unsigned int width,unsigned int height,unsigned int row_offset)
{
    unsigned int x,y;
    for (y = 0; y < height; ++y) {
        const unsigned char *source = video + y * video_stride;
        unsigned short *target = destination + y * width;
        for (x = 0; x < width; x += 2) {
            unsigned int y0 = source[x * 2], y1 = source[x * 2 + 1];
            unsigned int cb = source[x * 2 + 2], cr = source[x * 2 + 3];
            unsigned short first = pixel(y0, cb, cr, layers, layer_count, x, row_offset + y);
            unsigned short second = pixel(y1, cb, cr, layers, layer_count, x + 1, row_offset + y);
            target[x] = first;
            target[x + 1] = second;
        }
    }
}
