/* lib/xpp-settings (xpp_settings.h): the late-start hook and registries. */
#include "x70mod.h"
#include "fm_hook.h"
#include "xpp_settings.h"

extern struct x70_settings_file *const __xpp_settings_files_start[], *const __xpp_settings_files_end[];
extern void (*const __xpp_late_start_start[])(void), (*const __xpp_late_start_end[])(void);
/* Native UI mode (target symbol): 3 REC, 4 PLAY, 5 SETUP_REC, 6 SETUP_PLAY. */
extern volatile unsigned char ui_mode;

/* lib/bulk-zero, when the image lists it: clears the bulk region before anything else here runs. */
#if defined(XP4_TARGET) || defined(FM_XT20_BULK_REGION)
extern void xpp_bulk_zero(void) __attribute__((weak));
#endif
#ifdef XP4_TARGET
/* lib/settings' JSON workspace for this body (settings/xpp/workspace-pool or settings/xpp/workspace-static).
 * In the graphics pool (X-T3 5.11), the mods' block of it is taken before anything starts. */
#include "fm_settings_workspace.h"
/* lib/startup/xp4's deferred FM_BootBackground, polled on every late-start call after the first. */
extern void xp4_boot_poll(void) __attribute__((weak));
#ifdef XPP_SETTINGS_BOOT_PERIOD_MS
/* The next late-start call can be more than half a second away (X-Pro3 2.00, emulator: the overlays are loaded 14 ms
 * after the first call, the next call comes at 600 ms), so until FM_BootBackground has run a timer asks the UI thread
 * to poll again (xp4_boot_poll delivers once the overlays are in). */
#include "x70_lifetime.h"
#include "fm_event.h"
int x70_menu_post(void (*callback)(void));
static struct x70_timer boot_timer;
static void boot_tick(void) { (void)x70_menu_post(xp4_boot_poll); }
static int boot_delivered_once;
static void boot_delivered(void)
{
    boot_delivered_once = 1;
    (void)x70_timer_stop(&boot_timer);
}
FM_ON(FM_BootBackground, boot_delivered);
#endif
#endif

X70_SHARED static volatile int started, inits_done, ui_seen;
volatile int xpp_settings_start_errors;

int xpp_settings_started(void) { return started; }
int xpp_settings_inits_done(void) { return inits_done; }

int FM_XppUi_started(void)
{
    if (!ui_seen && ui_mode >= 3 && ui_mode <= 6)
        ui_seen = 1;
    return ui_seen;
}

int xpp_settings_late_start(unsigned int *args)
{
    struct x70_settings_file *const *file;
    void (*const *fn)(void);
    (void)args;
#if defined(XP4_TARGET) || defined(FM_XT20_BULK_REGION)
    if (xpp_bulk_zero)
        xpp_bulk_zero();
#endif
    if (started) {
#ifdef XP4_TARGET
        if (xp4_boot_poll)
            xp4_boot_poll();
#endif
        return 0;
    }
    /* The hook is REC-only in every measured start; start nothing in any other
     * mode (before the start mode is decided, updater, JIG) all the same. */
    if (!FM_XppUi_started())
        return 0;
#ifdef SETTINGS_WORKSPACE_POOL
    /* Not yet (the stock allocator was busy): start on a later call; nothing runs without it. */
    if (!FM_SettingsWorkspace_ready())
        return 0;
#endif
    started = 1;
    for (file = __xpp_settings_files_start; file < __xpp_settings_files_end; file++)
        if (x70_settings_start(*file, XPP_SETTINGS_PERIOD_MS) != 0)
            xpp_settings_start_errors++;
    for (fn = __xpp_late_start_start; fn < __xpp_late_start_end; fn++)
        (*fn)();
    /* XP4 delivers FM_BootSettings from this list. A reentrant menu lookup must
     * not finalize the stock lists before the last choice has enrolled. */
    inits_done = 1;
#if defined(XP4_TARGET) && defined(XPP_SETTINGS_BOOT_PERIOD_MS)
    /* The late-start list ran FM_BootSettings and FM_BootScreenOn, and FM_BootBackground too if the overlays were in. */
    if (xp4_boot_poll && !boot_delivered_once)
        (void)x70_timer_start(&boot_timer, X70_TIMER_PERIODIC, XPP_SETTINGS_BOOT_PERIOD_MS, boot_tick);
#endif
    return 0;
}

/* Stock first instruction of ui_display_off_policy (X-T20 2.11): push. */
FM_HOOK_ENTRY_ARGS(ui_display_off_policy, xpp_settings_late_start);
