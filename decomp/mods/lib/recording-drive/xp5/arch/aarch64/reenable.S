/* The interrupter re-enable at the end of an event in usbh_task_main (xhci.c, NOTES.md). Its own stem: a .S named like a portable .c replaces it. */
#include "fm_hook.h"

/* Stock at usbh_task_main + 0x14cc: IMAN |= 2 (read-modify-write, which writes back IP = 1 and so drops an event
 * that arrived meanwhile), then b usbh_task_main + 0xf94. Instead: write ERDP back with EHB cleared while IE is
 * still 0, so the controller raises IP again if the ring holds more events, then IMAN = 2 (IP 0, IE 1). Clobbers
 * x0..x2; the resume point is the loop head, reached from many paths, and none of them is live there. */
fm_hook_insn usbh_task_main + 0x14cc, FM_RecordingDriveXp5_reenable, 0xd2820401

.section .text.fm_recording_drive_xp5_reenable, "ax", %progbits
.balign 4
.global FM_RecordingDriveXp5_reenable
.type FM_RecordingDriveXp5_reenable, %function
FM_RecordingDriveXp5_reenable:
    adrp x1, FM_RecordingDriveXp5_interrupter
    ldr x1, [x1, :lo12:FM_RecordingDriveXp5_interrupter]
    ldr w0, [x1, #0x18]             /* ERDP low */
    ldr w2, [x1, #0x1c]             /* ERDP high */
    and w0, w0, #0xfffffff0
    orr w0, w0, #8                  /* EHB: write one to clear */
    str w0, [x1, #0x18]
    str w2, [x1, #0x1c]
    dsb sy
    mov w0, #2                      /* IE, IP 0 */
    str w0, [x1]
    b usbh_task_main + 0xf94
.size FM_RecordingDriveXp5_reenable, . - FM_RecordingDriveXp5_reenable
