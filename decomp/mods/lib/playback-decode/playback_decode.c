#include "fm_playback_decode.h"

unsigned int FM_playback_decode_shift(unsigned int width, unsigned int height,
                                      unsigned int workspace_bytes)
{
    if (width <= 4896 || width > 16384 || height > 16384 ||
        (width & 15) || (height & 7)) return 0;
    return ((width + 15) & ~15u) * ((height + 7) & ~7u) * 2 > workspace_bytes;
}
