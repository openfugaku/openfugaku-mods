/* Mid-function thunks. Both keep x0..x17, x30 and NZCV across the C call; the
 * callee is mod code built with -ffixed-x18. x16 carries the continuation:
 * it is dead at both resume points (NOTES.md). */
.macro save
    stp x0, x30, [sp, #-160]!
    stp x1, x2, [sp, #16]
    stp x3, x4, [sp, #32]
    stp x5, x6, [sp, #48]
    stp x7, x8, [sp, #64]
    stp x9, x10, [sp, #80]
    stp x11, x12, [sp, #96]
    stp x13, x14, [sp, #112]
    stp x15, x17, [sp, #128]
    mrs x9, nzcv
    str x9, [sp, #144]
.endm

.macro restore_tail
    ldr x9, [sp, #144]
    msr nzcv, x9
    ldp x15, x17, [sp, #128]
    ldp x13, x14, [sp, #112]
    ldp x11, x12, [sp, #96]
    ldp x9, x10, [sp, #80]
    ldp x7, x8, [sp, #64]
    ldp x5, x6, [sp, #48]
    ldp x3, x4, [sp, #32]
    ldp x1, x2, [sp, #16]
.endm

.macro continue_at symbol
    adrp x16, \symbol
    ldr x16, [x16, :lo12:\symbol]
    br x16
.endm

/* Replaces `ldr w0, [x0, #0x248]` in xm5_nr_subblock0; x30 is still its caller. */
.section .text.fm_movie_nr_xp5_preset, "ax", %progbits
.balign 4
.global FM_MovieNrXp5_preset
.type FM_MovieNrXp5_preset, %function
FM_MovieNrXp5_preset:
    save
    mov x1, x30
    bl FM_MovieNrXp5_presetValue
    mov w0, w0                      /* the replaced ldr w0 zero-extends */
    str x0, [sp]
    restore_tail
    ldp x0, x30, [sp], #160
    continue_at FM_MovieNrXp5_presetResume
.size FM_MovieNrXp5_preset, . - FM_MovieNrXp5_preset

/* Replaces `cmp w4, #2` in xm5_tnr_gate: replay it, or return 0 from the gate. */
.section .text.fm_movie_nr_xp5_temporal, "ax", %progbits
.balign 4
.global FM_MovieNrXp5_temporal
.type FM_MovieNrXp5_temporal, %function
FM_MovieNrXp5_temporal:
    save
    bl FM_MovieNrXp5_temporalOff
    mov w16, w0
    restore_tail
    ldp x0, x30, [sp], #160
    cbnz w16, 1f
    cmp w4, #2
    continue_at FM_MovieNrXp5_temporalResume
1:  mov w0, #0
    continue_at FM_MovieNrXp5_temporalSkip
.size FM_MovieNrXp5_temporal, . - FM_MovieNrXp5_temporal
