/* pc-connection X-Processor Pro provider: one word of stock's connect step.
 *
 * Stock presents its whole PTP personality in USB RAW CONV./BACKUP RESTORE (setting 0xBE = 3),
 * capture included. When the cable connects, ui_shooting_connect_action (argument 0x8c) then does:
 *   +0x10  input_pc_rec_set(1)               every USB mode
 *   +0x24  cmp r0, #3                        r0 = the stored USB mode
 *   +0x28  bne +0x30                         <- always taken here
 *   +0x2c  input_pc_control_mode_set(0)
 *   +0x50  input_raw_backup_set(1)           PTP then refuses PriorityMode and InitiateCapture
 *
 * Mode 1, the USB tethering mode the X-T20's menu does not offer, never runs that block. Skipping
 * it gives mode 3 the same PTP behavior. Disconnecting stays stock's and restores camera
 * priority. The stored setting stays 3, so nothing persistent changes. */
#include "fm_hook.h"
#include "../include/fm_pc_connection.h"

#define CONNECT_MODE_BRANCH 0x28
#define BNE_PAST_RAW_ONLY 0x1a00000a
#define B_PAST_RAW_ONLY 0xea00000a

extern void ui_shooting_connect_action(void);

FM_HOOK_CODE_WORD((const char *)&ui_shooting_connect_action + CONNECT_MODE_BRANCH,
                  B_PAST_RAW_ONLY, BNE_PAST_RAW_ONLY);

bool FM_PcConnection_rawModeTethers(void)
{
    return true;
}
