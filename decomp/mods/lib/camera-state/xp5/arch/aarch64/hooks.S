/* X-Processor 5 mode publish. The replaced stock instruction is
 * `str w0, [x19, #imm]` in ui_commit_pending_frame_mode, where x19 + imm is
 * ui_frame_mode and w0 holds the pending mode. Stock has already rotated the
 * old current mode into ui_frame_mode+4. The thunk performs the store through
 * the symbol, reports the old and new modes, and resumes after the store.
 * x16 is free there: stock does not set it before the site and calls a
 * function two instructions later. */
.section .text.fm_camera_state_xp5_publish, "ax", %progbits
.balign 4
.global FM_CameraStateXp5_publish
.type FM_CameraStateXp5_publish, %function
FM_CameraStateXp5_publish:
    stp x0, x30, [sp, #-160]!
    stp x1, x2, [sp, #16]
    stp x3, x4, [sp, #32]
    stp x5, x6, [sp, #48]
    stp x7, x8, [sp, #64]
    stp x9, x10, [sp, #80]
    stp x11, x12, [sp, #96]
    stp x13, x14, [sp, #112]
    stp x15, x17, [sp, #128]
    mrs x1, nzcv
    str x1, [sp, #144]
    adrp x2, ui_frame_mode
    add x2, x2, :lo12:ui_frame_mode
    str w0, [x2]                 /* the replaced store: current = pending */
    mov w1, w0                   /* new mode */
    ldr w0, [x2, #4]             /* previous mode, rotated by stock */
    bl FM_CameraStateXp5_stored
    ldr x1, [sp, #144]
    msr nzcv, x1
    ldp x15, x17, [sp, #128]
    ldp x13, x14, [sp, #112]
    ldp x11, x12, [sp, #96]
    ldp x9, x10, [sp, #80]
    ldp x7, x8, [sp, #64]
    ldp x5, x6, [sp, #48]
    ldp x3, x4, [sp, #32]
    ldp x1, x2, [sp, #16]
    ldp x0, x30, [sp], #160
    adrp x16, FM_CameraStateXp5_resume
    ldr x16, [x16, :lo12:FM_CameraStateXp5_resume]
    br x16
.size FM_CameraStateXp5_publish, . - FM_CameraStateXp5_publish
