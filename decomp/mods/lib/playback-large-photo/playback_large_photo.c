#include "fm_playback_large_photo.h"

volatile struct FM_PlaybackLargePhotoSize FM_PlaybackLargePhoto_asked;

void FM_PlaybackLargePhoto_show(uint32_t width, uint32_t height)
{
    if (width > FM_PlaybackLargePhoto_asked.width)
        FM_PlaybackLargePhoto_asked.width = width;
    if (height > FM_PlaybackLargePhoto_asked.height)
        FM_PlaybackLargePhoto_asked.height = height;
}
