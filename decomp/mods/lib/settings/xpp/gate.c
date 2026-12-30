/* When the settings engine may touch the SD card or a section's owner on
 * X-Processor Pro and X-Processor 4. */
#include "../include/target/fm_settings_platform.h"
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_shot.h"
#include "x70_lifetime.h"

#define READ(v) (*(volatile __typeof__(v) *)&(v))

/* Stock state bytes the idle gate reads (target symbols). X-T20 2.11 reads the
 * same bytes in rec_capture_available: the native mode (3 = REC), the capture
 * state (0 or 2: nothing in progress), the capture block flag and the private
 * RAW/backup flag. The gate is stricter than stock: it waits on any other
 * capture state. It also waits while a menu, chooser or popup is open
 * (menu_open, the open flag of the menu state block): a mod's staged preview
 * may request a save, which then runs after MENU/OK kept the value or
 * DISP/BACK restored it, so the committed value is the one encoded. */
extern volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;
#ifdef XPP_CARDIO_SHOT_QUIET_MS
/* Target switch (x100f-212.h): the capture state byte is stock's REC idle control state, not a shot
 * flag (value 1 stays after a menu exit; x100f-212.h XPP_CARDIO_S1_PIN). The shot itself is
 * FM_Cardio_captureActive() (lib/cardio: S2 and the other controls, S1 only while the switch is
 * down), checked by timer() with the shot window and again here, so a save no longer waits for the
 * next photo to clear a stale byte. */
#define CAPTURE_IDLE() (!FM_Cardio_captureActive())
#else
#define CAPTURE_IDLE() (READ(ui_capture_state) == 0 || READ(ui_capture_state) == 2)
#endif
/* x70_settings_power_window (x70_settings.h): while a mod holds it open (QUICK START's POWER OFF
 * decision, a committed menu included), mode and menu do not hold a save off; the capture, capture
 * block and RAW-transfer conditions still do. */
volatile int x70_settings_power_window;
#ifdef XPP_SETTINGS_SWITCH_OFF_MODE
/* Target switch (xs10-311.json): stock's operation mode for switching off. Stock's power switch writes it as the next
 * mode, closes the open menu and commits it about 0.3 s later, without REC in between from SET UP (5) or PLAY (4): a
 * change made in the camera's own SET UP waited for REC and was lost. A change that still waits is saved then, whatever
 * mode stock leaves. Nothing starts after the commit: stock closes the SD card 0.2 s later. Nothing is read from the SD
 * card unless a change waits. Once this mode is next, stock takes no other operation (0x020bb58c), so FORMAT cannot start. */
#define FM_SETTINGS_PART
#include "../include/x70_settings.h"
extern volatile unsigned char ui_mode_pending;
static int no_capture(void)
{
    return CAPTURE_IDLE() && READ(ui_capture_block) == 0 && READ(raw_backup_flag) == 0;
}
int FM_SettingsGate_idle(void)
{
    if (!no_capture()) return 0;
    if (READ(x70_settings_power_window)) return 1;
    if (READ(menu_open)) return 0;
    if (READ(ui_mode) == 3) return 1;
    return READ(ui_mode_pending) == XPP_SETTINGS_SWITCH_OFF_MODE && FM_NativeSettingsSavePending();
}
/* 1 while an open menu or a mode other than REC holds a save off, not a capture: switching off can end that for 0.3 s. */
int FM_SettingsGate_waits(void) { return no_capture() && !FM_SettingsGate_idle(); }
#else
int FM_SettingsGate_idle(void)
{
    if (READ(x70_settings_power_window) && CAPTURE_IDLE() && READ(ui_capture_block) == 0 && READ(raw_backup_flag) == 0)
        return 1;
    return READ(ui_mode) == 3 && CAPTURE_IDLE() &&
        READ(ui_capture_block) == 0 && READ(raw_backup_flag) == 0 &&
        READ(menu_open) == 0;
}
#endif
#ifdef XPP_UI_MODE_PLAY
X70_SHARED volatile int x70_settings_play_window;
int FM_SettingsGate_play(void)
{
    return READ(x70_settings_play_window)&&READ(ui_mode)==XPP_UI_MODE_PLAY&&
        CAPTURE_IDLE()&&READ(ui_capture_block)==0&&READ(raw_backup_flag)==0&&
        (READ(menu_open)==0||READ(x70_settings_play_window)==X70_SETTINGS_PLAY_OVER_MENU);
}
int FM_SettingsGate_inPlay(void) { return READ(ui_mode)==XPP_UI_MODE_PLAY; }
#else
int FM_SettingsGate_play(void) { return 0; }
int FM_SettingsGate_inPlay(void) { return 0; }
#endif
#ifdef FM_SETTINGS_READ_IN_MENU
/* RECIPES.JSN's READ may run while a menu is open: its decode only fills recipes' catalog, which is
 * empty until then (the RECIPES rows read READING CARD), and posts rx_catalog_ready to the ui task,
 * whose menu poll relabels and redraws the open menu. So may MYMENU.JSN's: its decode only fills
 * MY MENU's model, which takes no edit until then, and a menu opened right after power-on would
 * otherwise keep that tab's rows gray until it closes. Every stock-side condition still holds (REC,
 * no capture, no capture block, no RAW transfer; lib/cardio's stock-busy gate). SETTINGS.JSN/AF.JSN
 * reads and every save keep the full gate: their sections change settings an open menu shows, and
 * a staged preview's save must encode the committed value. */
int FM_SettingsGate_read(void)
{
    return READ(ui_mode) == 3 && CAPTURE_IDLE() &&
        READ(ui_capture_block) == 0 && READ(raw_backup_flag) == 0;
}
#endif
#ifdef XPP_CARDIO_SHOT_QUIET_MS
/* Target switch (x100f-212.h): no document work while a shot is taken or saved, nor for
 * XPP_CARDIO_SHOT_QUIET_MS after it. A tick's parse, apply or bundle decode runs 10-15 ms in stock's
 * software-timer dispatcher (prio 3, core 1) and holds off calc1 (prio 6, core 1); the still's
 * exposure handshake (saclac -> calc 0x154c, calc -> saclac 0x1531) then loses the race with the next
 * frame's imgdc -> saclac 0x14ec, saclac's machine 0x10 posts ERR_SYSTEM_HALT 0x901b and the camera
 * stops with live view frozen and the shot never saved. lib/cardio is still polled (recorded
 * callbacks, watchdog); the work resumes on the first tick after the window. */
X70_SHARED volatile unsigned int x70_settings_shot_waits;
/* Live view restarting is the same race: the shutter that closes a menu restarts live view and starts
 * the shot before the capture byte moves. The work waits for the same window after a menu closes. */
int dispatch_elapsed_milliseconds(int start_ticks);
static unsigned int menu_closed_at;
static unsigned char menu_was_open;
static int menu_window(void)
{
    unsigned char open=READ(menu_open);
    if(menu_was_open&&!open)menu_closed_at=(unsigned int)dispatch_elapsed_milliseconds(0)|1u;
    menu_was_open=open;
    return menu_closed_at&&((unsigned int)dispatch_elapsed_milliseconds(0)|1u)-menu_closed_at<XPP_CARDIO_SHOT_QUIET_MS;
}
#endif
int FM_SettingsGate_begin(void)
{
#ifdef XPP_CARDIO_SHOT_QUIET_MS
    if(menu_window()|FM_Cardio_shotWindow()){x70_settings_shot_waits++;(void)FM_Cardio_busy();return 0;}
#endif
#ifdef XPP_CARDIO_REC_INIT_GATE
    /* REC still (re)initializing after SET-UP or PLAY (lib/cardio): no document work, as in the shot window. */
    if(FM_Cardio_recSettling()){x70_settings_shot_waits++;(void)FM_Cardio_busy();return 0;}
#endif
    return 1;
}

void FM_SettingsPlatform_prepare(void) {}

#ifdef XPP_SETTINGS_SLICE
static struct x70_timer slice_timer;
int FM_SettingsPlatform_slice(void (*run)(void))
{
    return x70_timer_start(&slice_timer, X70_TIMER_ONESHOT, XPP_SETTINGS_SLICE_MS, run);
}
#endif

#ifdef FM_SETTINGS_NAMED_DOCUMENTS
void *FM_SettingsPlatform_allocate(unsigned int bytes) { return x70_malloc(bytes); }
void FM_SettingsPlatform_release(void *block) { x70_free(block); }
#endif
