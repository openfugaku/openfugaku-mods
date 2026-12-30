/* X-T20 2.11 only. Reproduce the mode-0 frame, cursor reset and scan
 * operands. The stock scan and all allocator mutations stay in stock. */
.syntax unified
.arm
.section .text.FM_XppGraphics_allocateFrom,"ax",%progbits
.balign 4
.global FM_XppGraphics_allocateFrom
.type FM_XppGraphics_allocateFrom,%function
FM_XppGraphics_allocateFrom:
    push {r3-r11, lr}
    add r11, sp, #0x24
    mov r4, r0
    mov r6, #0
    ldr r0, =graphics_extents
    str r6, [r0, #-8]
    ldr ip, =graphics_allocate_raw + 0x68
    bx ip
.size FM_XppGraphics_allocateFrom, .-FM_XppGraphics_allocateFrom
