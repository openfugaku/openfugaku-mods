#include "fm_screen_live_stretch.h"
#include "target/fm_screen_live_stretch_provider.h"

static FM_ScreenLiveStretchQuery owner;

void FM_Screen_setLiveStretch(FM_ScreenLiveStretchQuery query)
{
    owner = query;
}

unsigned int FM_Screen_liveStretch(void)
{
    const FM_ScreenLiveStretchQuery query = owner;
    return query ? query() : 100;
}
