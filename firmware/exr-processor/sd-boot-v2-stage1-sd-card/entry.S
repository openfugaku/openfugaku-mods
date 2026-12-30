.syntax unified
#include "x70_ota_cycles.h"
.arm
.section .start,"ax",%progbits
.global fm_sd_boot_v2_entry
fm_sd_boot_v2_entry:
    b 1f /* The per-firmware LED wrapper resumes at this instruction. */
1:  /* Start the stage-1 epoch before relocation or storage access. */
    mov r0, #7
    mcr p15, 0, r0, c9, c12, 0
    mov r0, #0x80000000
    mcr p15, 0, r0, c9, c12, 1
    isb
    ldr r2, =FM_BOOT_CYCLES_BASE
    mov r3, #0
    str r3, [r2]
    str r3, [r2, #4]
    mrs r4, cpsr
    mov r5, sp
    ldr r0, =__source
    ldr r1, =__sram
    ldr r2, =__length
1:  ldr r3, [r0], #4
    str r3, [r1], #4
    subs r2, r2, #4
    bne 1b
    dsb
    isb
    ldr pc, =fm_sd_boot_v2_relocated
.ltorg
.section .text.fm_sd_boot_v2_relocated,"ax",%progbits
fm_sd_boot_v2_relocated:
    ldr sp, =0x1d03f000
    ldr r2, =fm_sd_boot_v2_saved
    str r5, [r2]
    str r4, [r2, #4]
    bl fm_sd_boot_v2_main
    cmn r0, #1
    beq 3f
    cmp r0, #0
    beq 2f
    mov r1, r0
    ldr r2, =fm_sd_boot_v2_saved
    ldr sp, [r2]
    ldr r3, [r2, #4]
    msr cpsr_fsxc, r3
    mov r0, #0
    blx r1
2:  ldr r2, =fm_sd_boot_v2_saved
    ldr sp, [r2]
    ldr r3, [r2, #4]
    msr cpsr_fsxc, r3
    /* Stock's reset vector selects its own entry (0x1800 or 0x4000). */
    mov r0, #0
    bx r0
3:  wfi
    b 3b
.ltorg

.bss
.align 2
fm_sd_boot_v2_saved: .space 8
