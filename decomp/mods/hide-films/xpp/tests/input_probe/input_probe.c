/* Test-only observation of native UI key phases; never consumes or rewrites input. */
#include "x70_menu.h"
#include "xpp_settings.h"

volatile unsigned int FM_HideFilmsKeyPresses[16];
volatile unsigned int FM_HideFilmsKeyRepeats[16];
volatile unsigned int FM_HideFilmsKeyReleases[16];

static void observe(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code >= 16) return;
    if (phase == X70_MENU_KEY_PRESS) ++FM_HideFilmsKeyPresses[code];
    if (phase == X70_MENU_KEY_REPEAT) ++FM_HideFilmsKeyRepeats[code];
    if (phase == X70_MENU_KEY_RELEASE) ++FM_HideFilmsKeyReleases[code];
}
static void start(void) { x70_menu_input_observer = observe; }
XPP_LATE_START(start);
