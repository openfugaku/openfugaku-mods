/* X-S10 3.11: the two FILM SIMULATION BKT film stores become calls of
 * FM_Development_bracketFilm(record, frame, film) (../bracket.c), as on the X-T3
 * (../xt3-511/bracket_hooks.S); the registers and the request offset differ.
 *
 * still_record_setup + 0x170: `strb r3,[sl,#0x5c4]` puts frame 1's bracket film (request
 * +0x6c) in its record's request (sl + 0x5a8 + 0x1c), on the drive 6 path only.
 * still_record_clone + 0x70c: `strb r3,[r4,#0x5c4]` puts frame [fp,#-0x28]'s bracket film
 * (2 or 3, the record's u16 +0x311c) in the new record r4's request, in the drive 6 case of
 * its switch. Each thunk keeps r0-r3 and lr, aligns the stack to eight bytes around the call
 * with the old stack pointer in r12, which stock does not read after either store, and resumes
 * after the replaced store. */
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
fm_hook_insn still_record_setup + 0x170, FM_Development_bracketFirstFrame, 0xe5ca35c4

.global FM_Development_bracketNextFrame
.type FM_Development_bracketNextFrame, %function
FM_Development_bracketNextFrame:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r0, r4
    ldr r1, [fp, #-0x28]
    mov r2, r3
    bl FM_Development_bracketFilm
    pop {r0-r3, r12, lr}
    mov sp, r12
    b still_record_clone + 0x710
.size FM_Development_bracketNextFrame, .-FM_Development_bracketNextFrame
fm_hook_insn still_record_clone + 0x70c, FM_Development_bracketNextFrame, 0xe5c435c4
