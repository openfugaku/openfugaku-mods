/* What a provider finds: nothing before the first request, then the larger number of each side. */
#include "fm_playback_large_photo.h"
#include <assert.h>

static int is(uint32_t width, uint32_t height)
{
    return FM_PlaybackLargePhoto_asked.width == width && FM_PlaybackLargePhoto_asked.height == height;
}

int main(void)
{
    assert(is(0, 0));
    FM_PlaybackLargePhoto_show(6400, 4800);
    assert(is(6400, 4800));
    FM_PlaybackLargePhoto_show(7200, 100);
    assert(is(7200, 4800));
    FM_PlaybackLargePhoto_show(0, 0);
    assert(is(7200, 4800));
    return 0;
}
