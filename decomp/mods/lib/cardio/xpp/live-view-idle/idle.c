/* Idle live view from the bytes lib/settings' idle gate reads. */
#include "x70mod.h"
#include "../../include/fm_cardio_live_view.h"

extern volatile unsigned char ui_mode, ui_capture_state, ui_capture_block, raw_backup_flag, menu_open;

/* REC (3), no capture in progress, no capture block or RAW/backup work. */
int FM_Cardio_liveViewIdle(int menu)
{
    unsigned int status = ui_capture_state;
    return ui_mode == 3 && (status == 0 || status == 2) && ui_capture_block == 0 &&
        raw_backup_flag == 0 && (menu || menu_open == 0);
}
