#include "capture.h"
#include "capture/reccont/reccont.h"
#include "x70_menu.h"
#include "x70_menu_driver.h"

int FM_RecipeQr_captureHeld(void)
{
    /* Native multiple-exposure selector 0x5b, first review before acceptance. */
    return READ(record_primary_halfword_source.values[0x5b]) == 4;
}

int FM_RecipeQr_finishCapture(int save)
{
    if (!FM_RecipeQr_captureHeld())
        return -16;
    /* First-review DISP/BACK saves a partial image. LEFT discards the
     * original capture token and returns to an empty first exposure. */
    return x70_menu_driver_send_key(save ? X70_MENU_DRIVER_BACK : X70_MENU_DRIVER_ASCEND);
}
