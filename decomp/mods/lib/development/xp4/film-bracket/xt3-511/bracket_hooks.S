/* X-T3 5.11: the two FILM SIMULATION BKT film stores become calls of
 * FM_Development_bracketFilm(record, frame, film) (../bracket.c).
 *
 * still_record_setup + 0x170: `strb r3,[sl,#0x384]` puts frame 1's bracket film (request
 * +0x70) in its record's request (sl + 0x368 + 0x1c), on the drive 6 path only.
 * still_record_clone + 0x6bc: `strb r3,[r5,#0x384]` puts frame sb - r5's bracket film
 * (sb = r5 + the frame number, 2 or 3) in the new record r5's request, in the drive 6 case of
 * its switch. Each thunk keeps r0-r3 and lr, aligns the stack to eight bytes around the call
 * with the old stack pointer in r12, and resumes after the replaced store. */
#include "x70mod.h"
.syntax unified
.arm
.text

.global FM_Development_bracketFirstFrame
.type FM_Development_bracketFirstFrame, %function
FM_Development_bracketFirstFrame:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r0, sl
    mov r1, #1
    mov r2, r3
    bl FM_Development_bracketFilm
    pop {r0-r3, r12, lr}
    mov sp, r12
    b still_record_setup + 0x174
.size FM_Development_bracketFirstFrame, .-FM_Development_bracketFirstFrame
fm_hook_insn still_record_setup + 0x170, FM_Development_bracketFirstFrame, 0xe5ca3384

.global FM_Development_bracketNextFrame
.type FM_Development_bracketNextFrame, %function
FM_Development_bracketNextFrame:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r0, r5
    sub r1, sb, r5
    mov r2, r3
    bl FM_Development_bracketFilm
    pop {r0-r3, r12, lr}
    mov sp, r12
    b still_record_clone + 0x6c0
.size FM_Development_bracketNextFrame, .-FM_Development_bracketNextFrame
fm_hook_insn still_record_clone + 0x6bc, FM_Development_bracketNextFrame, 0xe5c53384
