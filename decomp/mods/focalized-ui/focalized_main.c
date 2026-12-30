#include "fm_event.h"
/* Focalized UI's registration: the root component and its apps, the menu apps'
 * stock driver, then the runtime that runs them. */
#include "focal_components.h"
#include "assets.h"
#include "runtime_app.h"
#include "session.h"
#include "session_platform.h"
#include "x70mod.h"

/* Read by tools: 1 from screen-on until the session registers. */
volatile int Focalized_startup;

int Focalized_startingUp(void) { return Focalized_startup; }

static void register_focal_runtime(void)
{
    Focalized_startup = 1;
    if (FM_FocalHost_attachPage(&Focalized_runtimeApp)) return;
    Focalized_sessionPlatformBoot();
}
FM_ON(FM_BootScreenOn, register_focal_runtime);

static void initialize_focalized_ui_main(void)
{
    if (Focalized_sessionRegister()) return;
    Focalized_startup = 0;
}
/* Registration posts UI work, so wait until the stock dispatcher is live. */
FM_ON(FM_BootBackground, initialize_focalized_ui_main);
