.syntax unified
.arm
.section .start,"ax",%progbits
.global fm_stage2_entry
.extern fm_stage2_main
.extern __bss_start
.extern __bss_end
.extern __stack_top

/* Entered by a call from the NAND bootloader, or by the relocated chain stub
 * with LR set to the bootloader's return address. The stage-1 stack is not
 * reused; the image supplies its own stack in the NOLOAD section.
 *
 * r0 carries the NUL-terminated firmware id, or zero for button SD boot. The
 * BSS clear below preserves it on its way to fm_stage2_main. */
fm_stage2_entry:
    ldr r4, =0x1d03ff00
    str lr, [r4, #8]
    ldr sp, =__stack_top
    push {lr}
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
1:
    cmp r1, r2
    strlo r3, [r1], #4
    blo 1b
    bl fm_stage2_main
    pop {pc}
.ltorg
