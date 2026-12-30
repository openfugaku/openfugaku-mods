@ X-Pro2 5.11 SD card: flash read-mode setup at the reset vector.
@
@ On SD boot nothing programs the SPI-NOR flash controller (0xfff14000), so
@ the firmware's demand-loaded reads (section 7!) come back with single-bit
@ errors. With this setup the full shooting screen, live view and JPEGs
@ worked from SD.
@ This trampoline runs at reset (MMU off, vector word 0x20 redirected here by
@ the target's card word) and reproduces the bench dumper's flash_pins() and
@ mode(1, 0xec, 0x1b985f, 0x2f) exactly, then jumps to the stock reset handler
@ 0x103000. Source of every constant:
@ the bench dumper's flash_pins()/mode() and TABLE row 2 (row = 2 * 7) with the row+4 / row+5 swap for gpio+0 /
@ gpio+4 and PORT2_EXTRA at gpio+0x1c. Only r0-r3, ARM mode, no stack use.

    .text
    .arm

    movw  r2, #0x4000
    movt  r2, #0xfff1           @ r2 = 0xfff14000, the flash controller
    movw  r3, #0xc080
    movt  r3, #0xfff0           @ r3 = 0xfff0c080, port 2 (the flash pins)

@ flash_pins(): TABLE[14..20] in the dumper's write order (+0x18, +0x0c,
@ +0x10, +0x08, +0x00, +0x04, the last two swapped table entries), then
@ PORT2_EXTRA at +0x1c.
    mov   r0, #0x110
    str   r0, [r3, #0x18]
    movw  r0, #0x5445
    movt  r0, #0xffff
    str   r0, [r3, #0x0c]
    movw  r0, #0x0001
    movt  r0, #0xffff
    str   r0, [r3, #0x10]
    movw  r0, #0x01ff
    movt  r0, #0xffff
    str   r0, [r3, #0x08]
    movw  r0, #0x0000
    movt  r0, #0xffff
    str   r0, [r3, #0x00]
    movw  r0, #0x000b
    movt  r0, #0xffff
    str   r0, [r3, #0x04]
    movw  r0, #0xfeab
    movt  r0, #0x3
    str   r0, [r3, #0x1c]       @ PORT2_EXTRA

@ The read-mode setup before the mode() call: clear FLASH+0x0c bits 0x700,
@ set the FLASH+0x08 field to 0x700.
    ldr   r1, [r2, #0x0c]
    bic   r1, r1, #0x700
    str   r1, [r2, #0x0c]
    ldr   r1, [r2, #0x08]
    bic   r1, r1, #0xf00
    orr   r1, r1, #0x700
    str   r1, [r2, #0x08]

@ mode(1, 0xec, 0x1b985f, 0x2f): sample word, control, read opcode, phases.
    mov   r1, #1
    str   r1, [r2, #0x2c]
    movw  r1, #0x985f
    movt  r1, #0x1b
    str   r1, [r2, #0x10]
    mov   r1, #0xec
    str   r1, [r2, #0x00]
    ldr   r1, [r2, #0x20]
    bic   r1, r1, #0x7f
    orr   r1, r1, #0x2f
    str   r1, [r2, #0x20]
@ End the aperture access, as the dumper does after every verified read.
    ldr   r1, [r2, #0x30]
    orr   r1, r1, #1
    str   r1, [r2, #0x30]

@ Jump to the stock reset handler the vector word held before the redirect.
    ldr   pc, [pc, #-4]
    .word 0x00103000
