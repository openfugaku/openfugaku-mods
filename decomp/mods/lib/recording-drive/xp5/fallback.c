/* X-Processor 5 recording drive: the SD card is drive A while no disk is attached (NOTES.md, "SD card
 * fallback"). The kind side is the thunk in arch/aarch64/kind.S. */
#include <stdbool.h>
#include <stdint.h>

#include "api.h"
#include "fm_hook.h"
#include "recording_drive_xp5.h"

/* Hooked at one call inside only, never called here. */
extern void md_monitor_task(void);

struct FM_RecordingDriveXp5_Fallback FM_RecordingDriveXp5_fallbackState;

/* The first media_state_get call of md_monitor_task, the presence poll of its tick. The call still goes through
 * the link recovery observer on media_state_get. */
static unsigned int poll_drive(unsigned long slot)
{
    unsigned int present = media_state_get(slot);
    if (slot != 0)
        return present;
    uint32_t drive = usbh_msc_drive_state;
    bool busy = false;
    if (drive == FM_RecordingDriveXp5_NO_MEDIUM) {
        volatile uint32_t *port = FM_RecordingDriveXp5_usb3Port();
        busy = port && FM_RecordingDriveXp5_portBusy(*port);
    }
    return FM_RecordingDriveXp5_fallback(&FM_RecordingDriveXp5_fallbackState, present, md_monitor_slot0_state,
                                         drive, xm5_rec_state != 0, busy, FM_RecordingDriveXp5_now(),
                                         FM_RecordingDriveXp5_hz());
}
FM_HOOK_CALL(md_monitor_task, media_state_get, 1, poll_drive);
