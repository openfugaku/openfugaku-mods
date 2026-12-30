/* Deliver boot subscribers away from the stock UI task's stack. The start
 * hook sets its once flag before entering, so this stack cannot be nested.
 * The X-T3 kernel faults when a preempted thread's saved stack pointer is
 * outside its block's stack bounds, so the switch goes through
 * FM_Tasks_callOnStack, which widens the bounds for the call. */
.syntax unified
.arm
.section .text.xp4_boot_run, "ax", %progbits
.balign 4
.global xp4_boot_run
.type xp4_boot_run, %function
xp4_boot_run:
    push {r0, r1, lr}
    ldr r0, =xp4_boot_stack_end
    ldr r1, =xp4_boot_dispatch
    mov r2, sp
    bl FM_Tasks_callOnStack
    pop {r0, r1, pc}
    .ltorg
.size xp4_boot_run, . - xp4_boot_run

/* Runs on the boot stack with r0 pointing at the {first, end} pair on the caller's stack. */
.section .text.xp4_boot_dispatch, "ax", %progbits
.balign 4
.type xp4_boot_dispatch, %function
xp4_boot_dispatch:
    ldm r0, {r0, r1}
    ldr r12, =FM_Event_dispatchState   /* bx interworks when the mods are Thumb */
    bx r12
    .ltorg
.size xp4_boot_dispatch, . - xp4_boot_dispatch

.section .bss.xp4_boot_stack, "aw", %nobits
.balign 8
xp4_boot_stack:
    .space 0x4000
xp4_boot_stack_end:
