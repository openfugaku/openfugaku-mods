/* The drive kind of slot 0 while the SD card is drive A (fallback.c, NOTES.md "SD card fallback"). */
#include "fm_hook.h"

/* media_drive_kind_get + 0x1c is `adrp x0, media_drive_table`, reached with w1 = table index (0 for slot 0, 1 for
 * slot -1). For index 0 in SD mode return kind 1 (SD card); otherwise do the stock entry lookup (adrp, add,
 * add x1) and resume at + 0x28, the `ldr w0, [x1, #8]`. Uses x0 and x1 only, like the replaced instructions. */
fm_hook_insn media_drive_kind_get + 0x1c, FM_RecordingDriveXp5_kindThunk, 0xd0002a40

.section .text.fm_recording_drive_xp5_kind, "ax", %progbits
.balign 4
.global FM_RecordingDriveXp5_kindThunk
.type FM_RecordingDriveXp5_kindThunk, %function
FM_RecordingDriveXp5_kindThunk:
    cbnz w1, 1f
    adrp x0, FM_RecordingDriveXp5_fallbackState
    ldr w0, [x0, :lo12:FM_RecordingDriveXp5_fallbackState]   /* on_sd, the first member */
    tbz w0, #0, 1f
    mov w0, #1
    ret
1:  adrp x0, media_drive_table
    add x0, x0, :lo12:media_drive_table
    add x1, x0, w1, sxtw #4
    b media_drive_kind_get + 0x28
.size FM_RecordingDriveXp5_kindThunk, . - FM_RecordingDriveXp5_kindThunk
