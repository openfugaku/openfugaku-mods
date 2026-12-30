/* Output ownership is published by the output driver. No reverse dependency
 * on a compositor implementation or a renderer is needed to read a picture. */
#include "../include/fm_screen_picture.h"
#include "x70mod.h"

/* Match the compositor's initial engine (zero) before its first open. */
static X70_SHARED volatile unsigned int active_engine;
static X70_SHARED FM_ScreenPictureCommit picture_observer;

unsigned int FM_Screen_activeEngine(void)
{
    return active_engine;
}

int FM_Screen_observePicture(FM_ScreenPictureCommit observer)
{
    if (!observer) return -22;
    if (__sync_bool_compare_and_swap(&picture_observer,
            (FM_ScreenPictureCommit)0, observer)) return 0;
    return picture_observer == observer ? 0 : -28;
}

void FM_Screen_publishOutput(unsigned int active, unsigned int engine,
                             unsigned int processing)
{
    active_engine = active;
    FM_ScreenPictureCommit observer = picture_observer;
    if (observer && active < 2 && engine == active && processing == 1)
        observer(engine, processing);
}
