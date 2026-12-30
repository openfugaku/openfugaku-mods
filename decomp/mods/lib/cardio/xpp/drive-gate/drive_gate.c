/* Stock's open branches into an endless-loop trap when the drive it is given is not mounted (X-T3 5.11,
 * storage_open_file_async 0x1132528), and the presence word is already set while stock is still initializing the
 * SD card at a cold boot. lib/cardio then treats the SD card as absent and fails an open before submitting it.
 *
 * storage_drive_table[0] is drive A, the SD card slot; it holds -1 until stock mounts the drive
 * (targets/xt3-511.json symbol_evidence). Camera evidence from #1082 (Richard Anggarda).
 */
#include "../include/fm_cardio_xpp_state.h"

extern const volatile int storage_drive_table[];

int FM_CardioXpp_driveMounted(void)
{
    return storage_drive_table[0] != -1;
}
