.syntax unified
.arm
.section .text,"ax",%progbits
.global stage3_marker_entry
stage3_marker_entry:
    mov r12, r0
    ldr r0, =0x1d03ff00
    ldr r1, =0x5a17c0de
    str r1, [r0]
    ldr r1, [r12, #0]
    str r1, [r0, #4]
    ldr r1, [r12, #8]
    ldr r1, [r1]
    str r1, [r0, #8]
    ldr r1, [r12, #12]
    ldr r1, [r1]
    str r1, [r0, #12]
    bx lr
.ltorg
