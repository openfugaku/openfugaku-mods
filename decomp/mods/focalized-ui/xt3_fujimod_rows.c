/* The STOCK look's FUJIMOD SET-UP rows below MENU STYLE for bodies without the X100VI look's menu
 * tree: BOOT SETUP (the SD autostart mod's; absent from an image without that mod) and HIDE
 * FEATURES. A BOOT SETUP change writes flash for a while, so the page shows a do-not-turn-off
 * message until it is done. */
#include "fm_features.h"
#include "fm_focal_host.h"
#include "xt3_fujimod_rows.h"

extern volatile int SdAutostart_installedState __attribute__((weak));
extern int SdAutostart_request(int install, void (*onCompleted)(void)) __attribute__((weak));
extern volatile int SdAutostart_busy __attribute__((weak));
extern const char *SdAutostart_pageText(unsigned int line) __attribute__((weak));
/* A target fact (sd-autostart/sd_autostart.c): the installer writes nothing before the page says that its message is shown. */
#ifndef FM_SD_AUTOSTART_MESSAGE_REQUIRED
#define FM_SD_AUTOSTART_MESSAGE_REQUIRED 0
#endif
extern volatile int SdAutostart_phase __attribute__((weak));
extern volatile int SdAutostart_drawnPhase __attribute__((weak));
extern volatile int SdAutostart_pageReports __attribute__((weak));
extern volatile int SdAutostart_quiet __attribute__((weak));
#define BOOT_SETUP_PRESENT() (&SdAutostart_installedState && SdAutostart_request)

/* The installer finished or refused the install (timer task): one redraw lets the page step, change or
 * drop the message and show the new value. No poll runs meanwhile. */
static void boot_completed(void) { FM_FocalHost_redraw(); }

/* Whether FUJIMOD SET-UP's row `index` (after MENU STYLE) is BOOT SETUP, else HIDE FEATURES. */
static int is_boot(unsigned int index) { return BOOT_SETUP_PRESENT() && index == 0u; }

unsigned int Focalized_xt3SetupCount(unsigned int list)
{
    if (list == FOCALIZED_XT3_SETUP_FEATURES) return fm_features_count();
    return 1u + (BOOT_SETUP_PRESENT() != 0);
}

const char *Focalized_xt3SetupLabel(unsigned int list, unsigned int index)
{
    if (list == FOCALIZED_XT3_SETUP_FEATURES) return fm_feature_label_at(index);
    return is_boot(index) ? "BOOT SETUP" : "HIDE FEATURES";
}

const char *Focalized_xt3SetupValue(unsigned int list, unsigned int index)
{
    int installed;
    if (list == FOCALIZED_XT3_SETUP_FEATURES) return fm_feature_hidden_at(index) ? "HIDE" : "SHOW";
    if (!is_boot(index)) return "";
    installed = SdAutostart_installedState;
    return installed < 0 ? "" : installed ? "AUTOMATIC" : "MANUAL";
}

int Focalized_xt3SetupOpensList(unsigned int list, unsigned int index)
{
    return list == FOCALIZED_XT3_SETUP_ROWS && !is_boot(index);
}

unsigned int Focalized_xt3SetupCurrent(unsigned int list, unsigned int index)
{
    if (list == FOCALIZED_XT3_SETUP_FEATURES) return fm_feature_hidden_at(index) != 0;
    return is_boot(index) && SdAutostart_installedState == 1;
}

const char *Focalized_xt3SetupChoice(unsigned int list, unsigned int index, unsigned int key)
{
    if (list == FOCALIZED_XT3_SETUP_FEATURES) return key ? "HIDE" : "SHOW";
    (void)index;
    return key ? "AUTOMATIC" : "MANUAL";
}

int Focalized_xt3SetupApply(unsigned int list, unsigned int index, unsigned int key)
{
    if (list == FOCALIZED_XT3_SETUP_FEATURES) return fm_feature_set_hidden_at(index, (int)key) != 0;
    if (!is_boot(index)) return 0;
    if (SdAutostart_request((int)key, boot_completed)) return 0;
    SdAutostart_pageReports = FM_SD_AUTOSTART_MESSAGE_REQUIRED;
    return 2;
}

const char *Focalized_xt3SetupBusyText(unsigned int key, unsigned int line)
{
    const char *text = SdAutostart_pageText ? SdAutostart_pageText(line) : 0;
    if (text) return text;
    if (line) return "DO NOT TURN OFF THE CAMERA";
    return key ? "INSTALLING AUTOSTART" : "REMOVING AUTOSTART";
}

int Focalized_xt3SetupBusy(void) { return &SdAutostart_busy && SdAutostart_busy; }
unsigned int Focalized_xt3SetupBusyPhase(void) { return &SdAutostart_phase ? (unsigned int)SdAutostart_phase : 0u; }
void Focalized_xt3SetupBusyShown(unsigned int phase) { if (&SdAutostart_drawnPhase) SdAutostart_drawnPhase = (int)phase; }

/* The shutter and PLAYBACK close the page although a change runs: the installer's own message takes over. */
void Focalized_xt3SetupMenuShown(int shown)
{
    if (!shown && Focalized_xt3SetupBusy() && SdAutostart_pageReports) SdAutostart_drawnPhase = SdAutostart_quiet = 0;
}
