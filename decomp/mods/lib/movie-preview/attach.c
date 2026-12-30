#include "fm_movie_preview.h"

/* Read by the body's hooks with a load-acquire. */
FM_MoviePreviewPicture FM_MoviePreview_picture;
FM_MoviePreviewTick FM_MoviePreview_tick;

void FM_MoviePreview_attach(FM_MoviePreviewPicture picture, FM_MoviePreviewTick tick)
{
    __atomic_store_n(&FM_MoviePreview_tick, tick, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_MoviePreview_picture, picture, __ATOMIC_RELEASE);
}
