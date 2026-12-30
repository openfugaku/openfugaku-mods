#include <assert.h>
#include <stdint.h>

#include "fm_movie_preview.h"

/* What the body's hooks read: nothing until a feature attaches, then the
 * attached functions, and either may be left out. */
extern FM_MoviePreviewPicture FM_MoviePreview_picture;
extern FM_MoviePreviewTick FM_MoviePreview_tick;

static int ticks;

static uint32_t own_picture(uint32_t stock)
{
    return stock + 0x1000u;
}

static void tick(void)
{
    ++ticks;
}

int main(void)
{
    assert(!FM_MoviePreview_picture && !FM_MoviePreview_tick);
    FM_MoviePreview_attach(own_picture, tick);
    assert(FM_MoviePreview_picture(0x16708000u) == 0x16709000u);
    FM_MoviePreview_tick();
    assert(ticks == 1);
    FM_MoviePreview_attach(0, tick);
    assert(!FM_MoviePreview_picture && FM_MoviePreview_tick == tick);
    return 0;
}
