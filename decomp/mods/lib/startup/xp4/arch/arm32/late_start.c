/* X-Processor 4: the late start of an image without lib/xpp-settings. The boot
 * events (boot.c) are delivered from the one late-start hook on the target's
 * `ui_display_off_policy`, which lib/xpp-settings owns together with the card
 * settings. A standalone card that subscribes to a boot event but keeps no mod
 * settings links this unit instead (the builder adds it only when the image
 * has no lib/xpp-settings): the same hook and the same REC-time gate, then the
 * registered late-start functions, then the boot dispatcher's poll on every
 * later call. It reads and writes no settings, files or flash. */
#include "x70mod.h"
#include "fm_hook.h"

extern void (*const __xpp_late_start_start[])(void), (*const __xpp_late_start_end[])(void);
/* Native UI mode (target symbol): 3 REC, 4 PLAY, 5 SETUP_REC, 6 SETUP_PLAY. */
extern volatile unsigned char ui_mode;
/* boot.c: FM_BootBackground once the overlays are loaded. */
extern void xp4_boot_poll(void);

static int xp4_late_started;

int xp4_settings_late_start(unsigned int *args)
{
    void (*const *fn)(void);
    (void)args;
    if (xp4_late_started) {
        xp4_boot_poll();
        return 0;
    }
    /* As lib/xpp-settings: REC-only in every measured start; nothing in any
     * other mode (before the start mode is decided, updater, JIG). */
    if (ui_mode < 3 || ui_mode > 6)
        return 0;
    xp4_late_started = 1;
    for (fn = __xpp_late_start_start; fn < __xpp_late_start_end; fn++)
        (*fn)();
    return 0;
}

FM_HOOK_ENTRY_ARGS(ui_display_off_policy, xp4_settings_late_start);
