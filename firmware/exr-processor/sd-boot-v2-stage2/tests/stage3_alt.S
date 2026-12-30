.syntax unified
.arm
.section .text,"ax",%progbits
.global stage3_marker_entry
stage3_marker_entry:
    ldr r0, =0x1d03ff00
    ldr r1, =0x600df00d
    str r1, [r0]
    bx lr
.ltorg
