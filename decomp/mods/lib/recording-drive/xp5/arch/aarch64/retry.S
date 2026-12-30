/* The soft retry's hooks inside usbh_task_main (gen1.c, NOTES.md "Soft retry"). Each thunk saves the caller-saved
 * registers and the flags, calls the C handler with the live registers of the site, replays the displaced
 * instruction and resumes after it; a handler that returns nonzero has handled the message, and the thunk leaves
 * through usbh_task_main + 0xf84, the task's "message done" path (ldr x0, [sp, #0xa8]: free it, next message). */
#include "fm_hook.h"

.macro save
    sub sp, sp, #0xb0
    stp x0, x1, [sp]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x29, x30, [sp, #0x90]
    mrs x9, nzcv
    str x9, [sp, #0xa0]
.endm

/* Restores everything; the handler's result is left in x16 (scratch at these sites). */
.macro restore_result
    str x0, [sp, #0xa8]
    ldr x9, [sp, #0xa0]
    msr nzcv, x9
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldr x17, [sp, #0x88]
    ldp x29, x30, [sp, #0x90]
    ldr x16, [sp, #0xa8]
    add sp, sp, #0xb0
.endm

.macro restore
    ldr x9, [sp, #0xa0]
    msr nzcv, x9
    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldp x16, x17, [sp, #0x80]
    ldp x29, x30, [sp, #0x90]
    add sp, sp, #0xb0
.endm

fm_hook_insn usbh_task_main + 0x858, FM_RecordingDriveXp5_transferThunk, 0x710006bf
fm_hook_insn usbh_task_main + 0x440, FM_RecordingDriveXp5_resetThunk, 0xd3505061
fm_hook_insn usbh_task_main + 0x3e8, FM_RecordingDriveXp5_dequeueThunk, 0xd3505061
fm_hook_insn usbh_task_main + 0x71c, FM_RecordingDriveXp5_strayThunk, 0x7100081f

.section .text.fm_recording_drive_xp5_retry, "ax", %progbits
.balign 4

/* + 0x858 `cmp w21, #1`: w21 completion code, x20 device, w22 dci - 2, w27 stream, x19 message, w28 bytes done,
 * x24 TRB. */
.global FM_RecordingDriveXp5_transferThunk
.type FM_RecordingDriveXp5_transferThunk, %function
FM_RecordingDriveXp5_transferThunk:
    save
    mov w0, w21
    mov x1, x20
    mov w2, w22
    mov w3, w27
    mov x4, x19
    mov w5, w28
    mov x6, x24
    bl FM_RecordingDriveXp5_transferEvent
    restore_result
    cbnz x16, 1f
    cmp w21, #1
    b usbh_task_main + 0x85c
1:  b usbh_task_main + 0xf84
.size FM_RecordingDriveXp5_transferThunk, . - FM_RecordingDriveXp5_transferThunk

/* + 0x440 `ubfx x1, x3, #16, #5` (Reset Endpoint completion): x3 command dword 3, x19 message. */
.global FM_RecordingDriveXp5_resetThunk
.type FM_RecordingDriveXp5_resetThunk, %function
FM_RecordingDriveXp5_resetThunk:
    save
    mov w0, w3
    mov x1, x19
    bl FM_RecordingDriveXp5_resetDone
    restore_result
    cbnz x16, 1f
    ubfx x1, x3, #16, #5
    b usbh_task_main + 0x444
1:  b usbh_task_main + 0xf84
.size FM_RecordingDriveXp5_resetThunk, . - FM_RecordingDriveXp5_resetThunk

/* + 0x3e8 `ubfx x1, x3, #16, #5` (Set TR Dequeue completion): x3 command dword 3, x19 message. */
.global FM_RecordingDriveXp5_dequeueThunk
.type FM_RecordingDriveXp5_dequeueThunk, %function
FM_RecordingDriveXp5_dequeueThunk:
    save
    mov w0, w3
    mov x1, x19
    bl FM_RecordingDriveXp5_dequeueDone
    restore_result
    cbnz x16, 1f
    ubfx x1, x3, #16, #5
    b usbh_task_main + 0x3ec
1:  b usbh_task_main + 0xf84
.size FM_RecordingDriveXp5_dequeueThunk, . - FM_RecordingDriveXp5_dequeueThunk

/* + 0x71c `cmp w0, #2` (transfer event without a TD): w0 event type, x19 message. */
.global FM_RecordingDriveXp5_strayThunk
.type FM_RecordingDriveXp5_strayThunk, %function
FM_RecordingDriveXp5_strayThunk:
    save
    mov x1, x19
    bl FM_RecordingDriveXp5_strayEvent
    restore
    cmp w0, #2
    b usbh_task_main + 0x720
.size FM_RecordingDriveXp5_strayThunk, . - FM_RecordingDriveXp5_strayThunk
