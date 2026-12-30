#include "x70mod.h"
#include "../../include/fm_screen_overlay_opacity.h"

/* The UI task writes them; the display's tasks and interrupts read them. */
X70_SHARED volatile unsigned int FM_Screen_menuPercent = 100;
X70_SHARED volatile unsigned int FM_Screen_indicatorPercent = 100;

static unsigned int percent(unsigned int value) { return value <= 100 ? value : 100; }

void FM_Screen_setOverlayOpacity(unsigned int menu, unsigned int indicators)
{
    FM_Screen_menuPercent = percent(menu);
    FM_Screen_indicatorPercent = percent(indicators);
}

unsigned int FM_Screen_menuOpacity(void) { return FM_Screen_menuPercent; }
unsigned int FM_Screen_indicatorOpacity(void) { return FM_Screen_indicatorPercent; }
