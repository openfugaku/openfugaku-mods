#include "fm_still_crop_jpeg.h"
#include <assert.h>

enum { HEIGHT = 4, PITCH = 6, PICTURE_PAIRS = 4, FILL = 0xff, PADDING = 0xee };

static unsigned int encode(void *context, const uint32_t *pixels)
{
    assert(pixels == context);
    for (unsigned int y = 0; y < HEIGHT; ++y) {
        const uint32_t *row = pixels + y * PITCH;
        assert(row[0] == FILL && row[PICTURE_PAIRS - 1] == FILL);
        assert(row[1] == (y == 1 ? 17 : y == 2 ? 49 : FILL));
        assert(row[2] == (y == 1 ? 19 : y == 2 ? 51 : FILL));
        assert(row[4] == PADDING && row[5] == PADDING);
    }
    return 17;
}

int main(void)
{
    const struct FM_StillJpegCanvas canvas = {PICTURE_PAIRS * 2, HEIGHT, PITCH};
    const struct FM_StillJpegRectangle input = {0, 0, 8, 4};
    const struct FM_StillJpegRectangle output = {2, 1, 4, 2};
    uint32_t source[HEIGHT * PITCH], scratch[HEIGHT * PITCH];

    for (unsigned int y = 0; y < HEIGHT; ++y) {
        for (unsigned int x = 0; x < PITCH; ++x) {
            source[y * PITCH + x] = y * 16 + x;
            scratch[y * PITCH + x] = PADDING;
        }
    }
    assert(FM_Still_cropResizeJpeg(source, scratch, &canvas, FILL, &input, &output,
                                  encode, scratch) == 17);
    return 0;
}
