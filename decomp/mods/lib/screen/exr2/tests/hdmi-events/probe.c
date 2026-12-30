#include "x70mod.h"
#include "fm_event.h"
#include "fm_screen.h"

X70_SHARED volatile unsigned int FM_Test_hdmiCalls;
X70_SHARED volatile unsigned int FM_Test_hdmiObserved[2];

static void record(void)
{
    FM_ScreenState state = FM_screenState();
    FM_Test_hdmiObserved[0] = state.outputs.hdmi_connected;
    FM_Test_hdmiObserved[1] = state.revision;
}
static void onScreenChanged(void)
{
    record();
    ++FM_Test_hdmiCalls;
}
FM_ON(FM_ScreenChanged, onScreenChanged);

void FM_Test_readHdmi(void) { record(); }
X70_SHARED void (*FM_Test_readHdmiEntry)(void);
static void testInit(void) { FM_Test_readHdmiEntry = FM_Test_readHdmi; }
FM_ON(FM_BootSettings, testInit);
