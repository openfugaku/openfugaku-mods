/* Core Button Remap state and decision. FM_ButtonRemap_remaps is the same on
 * every body; FM_ButtonRemap_filterEvent applies it to the XP4 UI event codes.
 * Compiles cleanly on the host for unit tests. */
#include "include/fm_button_remap.h"
#ifndef X70_MENU_KEY_PRESS
#define X70_MENU_KEY_PRESS 0u
#define X70_MENU_KEY_REPEAT 0x40u
#define X70_MENU_KEY_RELEASE 0x80u
#define X70_MENU_KEY_TO_STOCK(code) (-0x100 - (int)(code))
#endif

enum {
    MODE_REC = 3,
};

volatile struct FM_ButtonRemap_Probe FM_buttonRemapProbe;

volatile int FM_buttonRemapAeLock = FM_BUTTON_REMAP_DEFAULT;

unsigned int FM_ButtonRemap_aeLock(void) { return (unsigned int)FM_buttonRemapAeLock; }

void FM_ButtonRemap_setAeLock(unsigned int action)
{
    if (action >= FM_BUTTON_REMAP_ACTION_COUNT) return;
    if (FM_buttonRemapAeLock == (int)action) return;
    FM_buttonRemapAeLock = (int)action;
    FM_ButtonRemap_settingsChanged();
}

void FM_ButtonRemap_restoreDefaults(void)
{
    if (FM_buttonRemapAeLock == FM_BUTTON_REMAP_DEFAULT) return;
    FM_buttonRemapAeLock = FM_BUTTON_REMAP_DEFAULT;
    FM_ButtonRemap_settingsChanged();
}

int FM_ButtonRemap_remaps(int shooting, int menu_open, int focal_open, int feature_hidden)
{
    if (feature_hidden || !shooting || menu_open || focal_open ||
        FM_buttonRemapAeLock != FM_BUTTON_REMAP_MOVIE_REC) {
        ++FM_buttonRemapProbe.passthrough_ael;
        return 0;
    }
    return 1;
}

int FM_ButtonRemap_filterEvent(unsigned int code, unsigned int phase,
                               int ui_mode, int menu_open, int focal_open,
                               int feature_hidden)
{
    int result = 0;

    if (code != FM_KEY_AE_LOCK) return 0;

    FM_buttonRemapProbe.last_code = code;
    FM_buttonRemapProbe.last_phase = phase;

    /* The press's repeats and release follow it as MOVIE REC (fm_input.h). */
    if (FM_ButtonRemap_remaps(ui_mode == MODE_REC, menu_open, focal_open, feature_hidden) &&
        phase == X70_MENU_KEY_PRESS) {
        ++FM_buttonRemapProbe.press_rewrites;
        result = X70_MENU_KEY_TO_STOCK(FM_KEY_MOVIE_REC);
    }

    FM_buttonRemapProbe.last_result = result;
    return result;
}
