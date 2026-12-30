.syntax unified
.arm
.section .start,"ax",%progbits
.global fm_stage3_entry
.global fm_stage3_return
.extern fm_stage3_main
.extern __bss_start
.extern __bss_end
.extern __stack_top

/* Entered by a call from stage 2 with a pointer to the stage-3 handoff. The
 * stage-2 stack is not reused; this image supplies its own stack in the
 * NOLOAD section. Returning continues the stock boot. */
fm_stage3_entry:
    mov r12, sp
    mov r4, lr
    mov r5, r0
    ldr sp, =__stack_top
    push {r4, r5, r12}
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
1:
    cmp r1, r2
    strlo r3, [r1], #4
    blo 1b
    mov r0, r5
    bl fm_stage3_main
    pop {r4, r5, r12}
    mov sp, r12
fm_stage3_return:
    bx r4
.ltorg
