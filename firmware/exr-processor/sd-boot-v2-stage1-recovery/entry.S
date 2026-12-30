.syntax unified
.arm
.section .start,"ax",%progbits
.global fm_recovery_entry
/* The boot ROM loads ffboot.bin at 0 and branches here. Stock stage 1 is
 * loaded at 0 again before it runs, so move the program out of its way. */
fm_recovery_entry:
    /* Bit 0 of the trail word: the ROM ran this program. */
    ldr r0, =fm_recovery_trail
    mov r1, #1
    str r1, [r0]
    /* The ROM card routines time their delays with the cycle counter. */
    mov r0, #7
    mcr p15, 0, r0, c9, c12, 0
    mov r0, #0x80000000
    mcr p15, 0, r0, c9, c12, 1
    isb
    mrs r4, cpsr
    mov r5, sp
    ldr r0, =__source
    ldr r1, =__program
    ldr r2, =__length
1:  ldr r3, [r0], #4
    str r3, [r1], #4
    subs r2, r2, #4
    bne 1b
    dsb
    isb
    ldr pc, =fm_recovery_relocated
.ltorg
.section .text.fm_recovery_relocated,"ax",%progbits
fm_recovery_relocated:
    ldr sp, =__stack_top
    ldr r2, =fm_recovery_saved
    str r5, [r2]
    str r4, [r2, #4]
    bl fm_recovery_main
    cmp r0, #0
    bne 2f
    /* Stage 1 is verified in RAM at 0: run it as the ROM's handoff would. */
    ldr r2, =fm_recovery_saved
    ldr sp, [r2]
    ldr r3, [r2, #4]
    msr cpsr_fsxc, r3
    mov r0, #0
    bx r0
    /* Refused: spin rather than wait for an interrupt nothing will raise. */
2:  b 2b
.ltorg

.bss
.align 2
fm_recovery_saved: .space 8
