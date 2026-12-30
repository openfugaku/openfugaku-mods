/* Expand a packed EXR II ffboot.bin to the complete RAM image, then continue.
 *
 * The boot ROM copies ffboot.bin to RAM 0 one sector at a time, so its read
 * time follows the file size. A packed file keeps every initialized byte below
 * its length at the final address and stores the initialized bytes beyond it
 * in zero runs below it. This stage runs first from the reset literal: it
 * copies itself above the complete image, moves the stored bytes to their
 * final addresses, zeroes every run the full image holds as zero (including
 * the runs that carried data and its own original location), restores the
 * reset literal and enters the original continuation with the incoming
 * registers and flags. RAM below the complete image's end is then byte for
 * byte the unpacked image. No stack, MMIO or ROM routine is used.
 *
 * The card builder fills the header and records after assembly; every address
 * and size is a multiple of 32 bytes and no copy overlaps another copy, a zero
 * run, this stage or its relocated copy (checked by tools/sd_boot/sd_boot_v1_packed.py).
 */
.syntax unified
.arm
.section .text
.global packed_entry
packed_entry:
    str r0, saved_r0
    str r1, saved_r1
    str r2, saved_r2
    str r3, saved_r3
    str r4, saved_r4
    str r5, saved_r5
    str r6, saved_r6
    str r7, saved_r7
    str r8, saved_r8
    str r9, saved_r9
    str r10, saved_r10
    str r11, saved_r11
    str r12, saved_r12
    str lr, saved_lr
    mrs r0, cpsr
    str r0, saved_flags
    /* Copy the whole stage, header and records included, to the scratch address. */
    adr r0, packed_entry
    ldr r1, packed_scratch
    ldr r2, packed_size
1:  ldmia r0!, {r3-r10}
    stmia r1!, {r3-r10}
    subs r2, r2, #32
    bne 1b
    dsb sy
    mov r0, #0
    mcr p15, 0, r0, c7, c5, 0
    dsb sy
    isb sy
    ldr r1, packed_scratch
    add r1, r1, #(relocated - packed_entry)
    bx r1
relocated:
    adr r0, packed_records
    ldr r1, packed_copies
    cmp r1, #0
    beq 4f
2:  ldmia r0!, {r2, r11, r12}      /* destination, source, size */
3:  ldmia r11!, {r3-r10}
    stmia r2!, {r3-r10}
    subs r12, r12, #32
    bne 3b
    subs r1, r1, #1
    bne 2b
4:  mov r3, #0
    mov r4, #0
    mov r5, #0
    mov r6, #0
    mov r7, #0
    mov r8, #0
    mov r9, #0
    mov r10, #0
    ldr r1, packed_zeros
    cmp r1, #0
    beq 7f
5:  ldmia r0!, {r2, r12}           /* destination, size */
6:  stmia r2!, {r3-r10}
    subs r12, r12, #32
    bne 6b
    subs r1, r1, #1
    bne 5b
    /* The original location is zero in the complete image. */
7:  ldr r2, packed_origin
    ldr r12, packed_size
8:  stmia r2!, {r3-r10}
    subs r12, r12, #32
    bne 8b
    ldr r2, packed_vector
    ldr r3, packed_vector_value
    str r3, [r2]
    dsb sy
    mov r0, #0
    mcr p15, 0, r0, c7, c5, 0
    dsb sy
    isb sy
    ldr r0, saved_flags
    msr cpsr_f, r0
    ldr r0, saved_r0
    ldr r1, saved_r1
    ldr r2, saved_r2
    ldr r3, saved_r3
    ldr r4, saved_r4
    ldr r5, saved_r5
    ldr r6, saved_r6
    ldr r7, saved_r7
    ldr r8, saved_r8
    ldr r9, saved_r9
    ldr r10, saved_r10
    ldr r11, saved_r11
    ldr r12, saved_r12
    ldr lr, saved_lr
    ldr pc, packed_continuation
saved_r0: .word 0
saved_r1: .word 0
saved_r2: .word 0
saved_r3: .word 0
saved_r4: .word 0
saved_r5: .word 0
saved_r6: .word 0
saved_r7: .word 0
saved_r8: .word 0
saved_r9: .word 0
saved_r10: .word 0
saved_r11: .word 0
saved_r12: .word 0
saved_lr: .word 0
saved_flags: .word 0
/* Header, filled by the card builder. */
.global packed_scratch, packed_size, packed_origin, packed_continuation
.global packed_vector, packed_vector_value, packed_copies, packed_zeros, packed_records
packed_scratch: .word 0
packed_size: .word 0
packed_origin: .word 0
packed_continuation: .word 0
packed_vector: .word 0
packed_vector_value: .word 0
packed_copies: .word 0
packed_zeros: .word 0
.balign 32
/* Copy records (destination, source, size), then zero records (destination, size). */
packed_records:
