#include "fm_exposure_frame.h"

unsigned int FM_exposure_frame_share(unsigned int start, unsigned int end,
                                     unsigned int left, unsigned int right)
{
    unsigned int low = start > left ? start : left, high = end < right ? end : right;
    return high > low ? ((high - low) * 256u + (end - start) / 2) / (end - start) : 0;
}
