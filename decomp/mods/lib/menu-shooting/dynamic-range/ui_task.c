/* The UI task half of stock-settings/exr2/tone-range: it posts through
 * lib/menu, which itself reaches stock-settings. */
#include "x70mod.h"
#include "api.h"
#include "x70_menu.h"
#include "fm_stock_tone_range.h"

/* A choice commits inside stock's menu commit, deep on the UI task's stack
 * (3 KB on the X100T 1.11, channel 1 at 0xda5f00). Applying DR, HIGHLIGHT and
 * SHADOW from there overran it at ISO 800 with DR AUTO: the stock task
 * watchdog (0x009411f0) found the stack canary changed and halted the camera.
 * The choice is applied from its own UI packet instead, on a shallow stack.
 * Without a free post slot, apply here as before. */
void FM_StockToneRange_commit(void (*change)(void))
{
    if (x70_menu_post(change) != 0) change();
    /* Stock returned to the page before this packet, so it still shows
     * DYNAMIC RANGE and the tone rows as they were. Packets run in order. */
    (void)x70_menu_post(x70_menu_update_availability);
}

int FM_StockToneRange_post(void (*work)(void)) { return x70_menu_post(work); }
