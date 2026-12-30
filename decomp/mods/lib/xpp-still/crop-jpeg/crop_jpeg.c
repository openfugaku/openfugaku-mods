#include "fm_still_crop_jpeg.h"

void FM_Still_packCrop(const uint32_t *source, uint32_t *destination,
    const struct FM_StillJpegCanvas *canvas, uint32_t fill,
    const struct FM_StillJpegRectangle *input, const struct FM_StillJpegRectangle *output)
{
    unsigned int dx = (input->width << 16) / output->width;
    unsigned int dy = (input->height << 16) / output->height;
    unsigned int first = output->left / 2, last = first + output->width / 2;
    unsigned int pairs = canvas->width / 2, rows = canvas->height, pitch = canvas->pitch_words;
    unsigned int x, y;

    /* Sample whole pairs at pixel centers to preserve the producer's packing. */
    for (y = 0; y < rows; ++y) {
        const uint32_t *input_row = 0;
        uint32_t *output_row = destination + y * pitch;
        if (y >= output->top && y - output->top < output->height) {
            unsigned int row = ((y - output->top) * dy + dy / 2) >> 16;
            input_row = source + (input->top + row) * pitch + input->left / 2;
        }
        for (x = 0; x < pairs; ++x)
            output_row[x] = input_row && x >= first && x < last
                ? input_row[((x - first) * dx + dx / 2) >> 16] : fill;
    }
}

unsigned int FM_Still_cropResizeJpeg(const uint32_t *source, uint32_t *scratch,
    const struct FM_StillJpegCanvas *canvas, uint32_t fill,
    const struct FM_StillJpegRectangle *input, const struct FM_StillJpegRectangle *output,
    FM_StillJpegEncode *encode, void *request)
{
    FM_Still_packCrop(source, scratch, canvas, fill, input, output);
    return encode(request, scratch);
}
