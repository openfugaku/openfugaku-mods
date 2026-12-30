#include "x70mod.h"
#include "fm_event.h"
#include "fm_burst_stack.h"
#include "../../include/x70_record_metadata.h"
#include "../../include/fm_picture_exposure_time.h"

/* Words of stock's struct capture_common_metadata. */
#define TV_NUMERATOR (0x14c / 4)
#define TV_DENOMINATOR (0x150 / 4)

X70_SHARED static volatile unsigned int time_ms;
X70_SHARED static volatile int time_tv;

void FM_PictureMetadata_exposureTime(unsigned int milliseconds, int tv)
{
    if (milliseconds) time_tv = tv;
    __sync_synchronize();
    time_ms = milliseconds;
}

/* Qualification: each frame of a burst as the camera described it. */
#define SOURCES 16
X70_SHARED unsigned int FM_PictureExposure_sources[SOURCES][6];

static void completed(const struct x70_record_metadata *event)
{
    unsigned int *words = (void *)event->common;
    const unsigned int milliseconds = time_ms;
    unsigned int frame, i;
    if (!milliseconds) return;
    frame = FM_BurstStack_frames();
    if (frame && frame <= SOURCES)
        for (i = 0; i < 6; ++i) FM_PictureExposure_sources[frame - 1][i] = words[i];
    words[0] = milliseconds;
    words[1] = 1000;
    ((int *)words)[TV_NUMERATOR] = time_tv;
    words[TV_DENOMINATOR] = 100;
}
X70_SHARED static struct x70_record_metadata_observer observer = {.completed = completed};
static void observe(void) { (void)x70_record_metadata_observe(&observer); }
FM_ON(FM_BootSettings, observe);
