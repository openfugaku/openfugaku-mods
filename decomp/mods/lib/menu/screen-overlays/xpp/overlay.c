/* lib/menu/screen-overlays on the X-Processor Pro 2.11: passive screen overlays and the foreground painter
 * (contract: lib/menu/include/x70_screen_overlay.h; this body: ../README.md; registry: ../registry.c).
 *
 * The X70 draws registered overlays where overlay_render_event calls
 * overlay_draw_active_aux_text, the late pass of every OSD render (overlay.c). The X-T20 has
 * the same pass: both renderers (live view and the general one) reset the object pool at their
 * top, queue the stock view's objects and end with the aux-text drawer
 * overlay_draw_active_aux_text (xpro-lab docs/research/firmware/xt20-overlay-pass.md). Its entry
 * is hooked here: stock aux text runs first, then the passive overlays (unless the foreground
 * painter is visible), then the foreground painter, each queuing OSD objects into the pool
 * stock draws after the pass. Because the pool is rebuilt every pass, painters queue their
 * objects on every call.
 *
 * Differences from the X70: the foreground painter is drawn after stock content but stock
 * shooting information is not hidden (no counterpart of the X70 hiding path is known), and
 * x70_screen_overlay_post (UILIB posting) is not provided; x70_menu_post runs on the ui task. */
#include "x70_menu.h"
#include "x70_screen_overlay.h"
#include "fm_hook.h"
#include "xpp_settings.h"
#include "../registry.h"

/* overlay_draw_active_aux_text(void): stock first, as the X70 x70_menu_overlay_aux. */
void overlay_aux_hook_stock(void);
extern int FM_XppStill_playbackWaitVisible(void) __attribute__((weak));
int overlay_aux_hook(unsigned int *args)
{
    (void)args;
    /* A start that has not reached a UI mode (JIG, updater) draws stock alone: the hook
     * declines before it stores anything. */
    if (!FM_XppUi_started())
        return 0;
    FM_ENTRY_ARGS_STOCK(overlay_aux_hook, void (void))();
    if (FM_XppStill_playbackWaitVisible && FM_XppStill_playbackWaitVisible())
        return 1;
    x70_screen_overlay_run();
    return 1;
}
FM_HOOK_ENTRY_ARGS(overlay_draw_active_aux_text, overlay_aux_hook);
