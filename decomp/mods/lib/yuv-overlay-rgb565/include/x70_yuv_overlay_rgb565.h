#ifndef X70_YUV_OVERLAY_RGB565_H
#define X70_YUV_OVERLAY_RGB565_H

struct x70_yuv_overlay_layer {
    const unsigned char *pixels;
    unsigned int stride, width, height, x, y, alpha;
};
/* Convert packed Y0 Y1 Cb Cr video with the LCD's BT.601 full-range matrix
 * and bottom-to-top straight-alpha A B G R layers to top-down RGB565. The
 * first layer covers the full frame. Width must be even; strides are bytes. */
void x70_yuv_overlay_rgb565(unsigned short *destination,
    const unsigned char *video, unsigned int video_stride,
    const struct x70_yuv_overlay_layer *layers, unsigned int layer_count,
    unsigned int width, unsigned int height, unsigned int row_offset);

#endif
