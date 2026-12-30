/* The X-T30 2.01 publishes a mode change by rotating frame_policy's mode
 * bytes: previous <- current at 0x01010c38, then current <- pending at
 * 0x01010c40. Only that publish store is replaced (the X30 1.03 shape), so a
 * commit that lands on the same mode reports nothing. The previous mode is the
 * byte the stock code rotated into +0x109; the new mode is the pending byte in
 * r3, which the hook stores itself. */
#include "x70mod.h"
.syntax unified
.arm
.text

/* All sites replace a store. Save the interrupted volatile registers and flags,
 * perform the store, then report its old and new values on the UI task. */
.macro begin_hook name
.global \name
.type \name, %function
\name:
    push {r0-r3,r12,lr}
    mrs r12, cpsr
    push {r12,lr}
.endm
.macro end_hook name, stock, offset
    pop {r12,lr}
    msr cpsr_f, r12
    pop {r0-r3,r12,lr}
    b \stock+\offset+4
.size \name, .-\name
.endm

/* Some interrupted stock functions have a four-byte-aligned stack. */
.macro call_aligned function
    mov r12, sp
    bic sp, sp, #7
    push {r12,lr}
    bl \function
    pop {r12,lr}
    mov sp, r12
.endm

begin_hook FM_CameraStateXp4_modeStore
    ldrb r0, [r4,#0x109]         @ previous current mode, rotated at 0x01010c38
    strb r3, [r4,#0x108]         @ the replaced store: current = pending
    mov r1, r3                   @ new mode
    call_aligned FM_CameraStateXp4_stored
end_hook FM_CameraStateXp4_modeStore, ui_commit_pending_frame_mode, 0x20
fm_hook_insn ui_commit_pending_frame_mode+0x20, FM_CameraStateXp4_modeStore, 0xe5c43108, FM_PHASE_MAIN
