/* X-Processor 5 recording drive: the USB mass-storage disk is drive A (NOTES.md). */
#include <stdint.h>

#include "api.h"
#include "fm_gpt_partition.h"
#include "fm_hook.h"
#include "../include/fm_recording_drive.h"
#include "recording_drive_xp5.h"

/* Stock functions that are only patched inside or hooked at a call, never called here. */
extern void volume_info_get(void);
extern void usb_vbus_change_handler(void);
extern void volume_mount(void);
extern void md_monitor_task(void);

void FM_RecordingDriveUsb(void)
{
}

enum { MEDIA_KIND_SD = 1, MEDIA_KIND_USB = 3, MEDIA_CLASS_STOCK = 2, MEDIA_CLASS_FAST = 1 };
#define MOV_W0(n) (0x52800000u | (unsigned int)(n) << 5)
#define RET 0xd65f03c0u
#define NOP 0xd503201fu

/* 1. Drive A (entry 0 of the drive table) is of kind USB mass storage: the slot monitor starts the host stack at the
 * boot insert event and mounts the disk. */
FM_HOOK_WORD((unsigned long)media_drive_table + 8, MEDIA_KIND_USB, MEDIA_KIND_SD, FM_PHASE_STARTUP);

/* 2. The slot reports class 1, so the boot scan and the cable monitor post the insert without asking for VBUS: the
 * disk is self-powered and the camera never has to source or detect it. */
FM_HOOK_CODE_WORD((unsigned long)&volume_info_get + 0x16c, MOV_W0(MEDIA_CLASS_FAST), MOV_W0(MEDIA_CLASS_STOCK));
FM_HOOK_CODE_WORD((unsigned long)&volume_info_get + 0x440, MOV_W0(MEDIA_CLASS_FAST), MOV_W0(MEDIA_CLASS_STOCK));

/* 3. The powered adapter is not a PC: no USB device mode, no connect message, no key press for the cable. The cable
 * getter becomes `mov w0,#0; ret` in place; the OTG boot check and the cable handler skip their VBUS branch. */
FM_HOOK_CODE_WORD((unsigned long)&usb_cable_present_gpio, MOV_W0(0), 0xa9bf7bfdu);     /* stp x29,x30,[sp,#-0x10]! */
FM_HOOK_CODE_WORD((unsigned long)&usb_cable_present_gpio + 4, RET, 0x910003fdu);       /* mov x29,sp */
FM_HOOK_CODE_WORD((unsigned long)&usb_otg_init + 0xdc, NOP, 0x3707fe80u);              /* tbnz w0,#0: VBUS at boot */
FM_HOOK_CODE_WORD((unsigned long)&usb_vbus_change_handler + 0x34, NOP, 0x54000081u);   /* b.ne: cable handler */

/* 4. After a spontaneous unplug the slot monitor's unmount (state 5) stops the host stack (MscFin); keep it running
 * so a disk plugged in again is enumerated. Eject and power-off still call MscFin on their own paths. */
FM_HOOK_CODE_WORD((unsigned long)&md_monitor_task + 0x4fc, NOP, 0x540000e0u);          /* b.eq to the MscFin call */

/* 5. The mount takes the first MBR entry of sector 0; a GPT disk has only the protective entry. */
static int read_sector(void *context, unsigned int lba, unsigned char *sector)
{
    (void)context;
    return media_read_sectors(lba, 1, sector);
}

static unsigned int partition_start(const unsigned char *sector)
{
    return FM_GptPartitionStart((unsigned char *)sector, mbr_first_start_lba(sector), read_sector, 0);
}
FM_HOOK_CALL(volume_mount, mbr_first_start_lba, 3, partition_start);

/* 6. USB 3 link recovery, looked at on every tick of the media task while the host driver runs without a medium:
 * the first link training after a cold boot or a plug often ends in Inactive or RxDetect, and a warm reset of the
 * port trains it (NOTES.md). */
static struct FM_RecordingDriveXp5_Recovery recovery;

static void recover_link(unsigned long slot)
{
    (void)slot;
    uint32_t driver = usbh_msc_drive_state;
    if (driver == FM_RecordingDriveXp5_MEDIUM) {
        FM_RecordingDriveXp5_mediumUp(&recovery);
        return;
    }
    if (driver != FM_RecordingDriveXp5_NO_MEDIUM)
        return;
    uint64_t now = FM_RecordingDriveXp5_now(), hz = FM_RecordingDriveXp5_hz();
    FM_RecordingDriveXp5_noMedium(&recovery, now);
    volatile uint32_t *port = FM_RecordingDriveXp5_usb3Port();
    if (!port)
        return;
    if (FM_RecordingDriveXp5_warmReset(&recovery, *port, now, hz))
        *port = FM_RecordingDriveXp5_WARM_RESET;
}
FM_HOOK_ENTRY_OBSERVER(media_state_get, recover_link);
