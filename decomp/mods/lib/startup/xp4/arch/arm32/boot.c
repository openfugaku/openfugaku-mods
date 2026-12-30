/* X-Processor 4: boot events. The body has no verified stock boot calls, so the
 * three events are delivered, in order, by the one late-start function that
 * lib/xpp-settings runs on the UI thread after the settings sections started.
 * The boot image is loaded before that REC-only hook runs in a full-image SD card
 * boot. In a boot from internal flash (flash-loader card, or an update with the mods
 * built in) the application loads its overlay unit itself, and the first late start
 * can come before that load finishes: X-Pro3 2.00 in the emulator, late start at tick
 * 31.69M, overlay loaded at 32.54M. FM_BootBackground promises every overlay loaded,
 * so where the target names the application's loaded flags it waits for them: it runs
 * at the first late-start call (lib/xpp-settings polls xp4_boot_poll on every later
 * call) that sees the overlay case's loaded flag set, or the table's preloaded flag
 * of a full-image card boot. A target without the flags delivers at once, as before. */
#include "fm_event.h"

extern void xp4_boot_run(const FM_Subscriber *first, const FM_Subscriber *end);
/* Target symbols, optional: the application's loaded flag of the overlay case (byte), and the
 * table's preloaded flag (byte, nonzero only in a full-image SD card boot). */
extern volatile unsigned char xp4_overlay_loaded __attribute__((weak));
extern volatile unsigned char xp4_table_preloaded __attribute__((weak));

static int xp4_background_delivered;

static int xp4_overlays_loaded(void)
{
    if (!&xp4_overlay_loaded)
        return 1;
    if (&xp4_table_preloaded && xp4_table_preloaded)
        return 1;
    return xp4_overlay_loaded != 0;
}

/* Runs FM_BootBackground once, on the UI thread, when the overlays are loaded. */
void xp4_boot_poll(void)
{
    if (xp4_background_delivered || !xp4_overlays_loaded())
        return;
    xp4_background_delivered = 1;
    xp4_boot_run(__start_fm_ev_FM_BootBackground, __stop_fm_ev_FM_BootBackground);
}

static void xp4_boot_deliver(void)
{
    xp4_boot_run(__start_fm_ev_FM_BootSettings, __stop_fm_ev_FM_BootSettings);
    xp4_boot_run(__start_fm_ev_FM_BootScreenOn, __stop_fm_ev_FM_BootScreenOn);
    xp4_boot_poll();
}
/* This is the settings-ready UI delivery, distinct from the other providers'
 * Background point. The late-start runner retains this section. */
static void (*const xp4_boot_delivery)(void)
    __attribute__((used, section(".xpp.late_start.xp4_boot_deliver"))) = xp4_boot_deliver;
