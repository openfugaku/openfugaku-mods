/* IRQ and rendering tasks share these flags through the uncached alias. */
#include "../include/fm_screen_picture.h"
#include "x70mod.h"

static X70_SHARED struct FM_ScreenPictureWatch picture_watch;

struct FM_ScreenPictureWatch *FM_Screen_pictureWatch(void)
{
    return &picture_watch;
}
