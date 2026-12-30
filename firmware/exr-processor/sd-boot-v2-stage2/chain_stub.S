.syntax unified
.arm

/* Relocated stage-2 copy stub.
 *
 * r0 points to struct fm_stage2_chain_args:
 *   source, destination, length (bytes, rounded to four), entry,
 *   control, bootloader return address, firmware id.
 *
 * The stub runs from FM_STAGE2_STUB_BASE, outside the destination range. It
 * copies the new image into place, records the chain handoff, restores the
 * bootloader return address in LR, hands the firmware id to the new entry in
 * r0, and jumps to it. */
.section .text.fm_stage2_chain_stub,"ax",%progbits
.global fm_stage2_chain_stub
.global fm_stage2_chain_stub_end
.type fm_stage2_chain_stub, %function
fm_stage2_chain_stub:
    push {r4-r9}
    mov r12, r0
    ldmia r12, {r4-r9}
    mov r0, r4
    mov r1, r5
    mov r2, r6
1:
    cmp r2, #0
    beq 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    sub r2, r2, #4
    b 1b
2:
    ldr r3, =0x53433243
    str r3, [r8]
    mov r3, #1
    str r3, [r8, #4]
    str r9, [r8, #8]
    ldr r3, =0xacbccdbc
    str r3, [r8, #12]
    ldr r0, [r12, #24]
    mov lr, r9
    bx r7
.ltorg
fm_stage2_chain_stub_end:
