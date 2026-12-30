#include "fm_capture_formats.h"

#define PAIR(w, h, ...) (w) | ((h) << 16),
/* Each pair is one aligned word, read and written whole. */
static volatile unsigned int ratios[] = {
    0, FM_ASPECT_CATALOG(PAIR)
    [FM_CAPTURE_CUSTOM] = FM_CUSTOM_WIDTH | (FM_CUSTOM_HEIGHT << 16),
};

int FM_CaptureFormats_aspect(unsigned int index, unsigned short pair[2])
{
    if (index >= sizeof ratios / sizeof ratios[0])
        return 0;
    unsigned int value = ratios[index];
    pair[0] = (unsigned short)value;
    pair[1] = (unsigned short)(value >> 16);
    return 1;
}

void FM_CaptureFormats_custom(const unsigned short pair[2])
{
    unsigned int value = pair[0] | ((unsigned int)pair[1] << 16);
    ratios[FM_CAPTURE_CUSTOM] = value;
}
