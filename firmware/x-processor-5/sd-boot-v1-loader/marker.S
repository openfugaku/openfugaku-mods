/* E5b-3: the marker of the XP5 copy-stub build.
 *
 * The packager (fujimod, redirect.rs) writes this program into the zero padding that the linker left
 * between the last literal of the X100VI 1.31 section 0 (the EL3 entry code) and its first
 * exception vector table, and replaces the first instruction of the section's entry point by a `b`
 * to the first instruction below. The loader proves that every changed word is the bound one in the
 * DRAM copy and the bound stock word in the flash, and the copy stub of E5b-2 checks the changed
 * section at the moment of use (the CRC-32 of the section with these words in it) and falls back to
 * the flash's section otherwise, so this program only ever runs if every word of it is the bound one.
 *
 * It runs once on each core that enters the section (all four do, after the reset stage's barrier),
 * at EL3 with the MMU and caches off, interrupts masked, with the registers of the stage's `br` into
 * the section (x0, x1 are the arguments the section's entry passes on) and the stage's stack:
 *   - the first instruction is the instruction the hook displaced (`mov x20, x0`), so everything
 *     the section's own code finds when it resumes is what it would have found;
 *   - x21 is the one scratch register of the core test: the section's next instruction writes it
 *     (`mov x21, x1`), so it is dead here. No other register is changed and no flag: nothing below
 *     sets a flag (cbnz and counted loops with `sub`, never `subs`), and x0 to x9 are saved on the
 *     stack and restored;
 *   - a core that is not core 0 (MPIDR affinity levels 0 and 1 both zero: the section's own core
 *     number is Aff0 or Aff1, depending on the CPU part, so both are tested) returns at once;
 *   - core 0 saves x0 to x9 in an 80-byte frame below the stack pointer, drives the lamp exactly as
 *     the copy stub does (the prelude's own pin writes for both pins, then the data registers),
 *     shows ORANGE, then GREEN, then ORANGE, then dark, each for a counted loop, puts the bit at +8 of
 *     both ports back as the stage had it, restores x0 to x9 and the stack pointer, and returns.
 * Its only memory writes are the 80-byte frame (dead stack below the stack pointer) and the lamp's
 * PIO registers (the same registers, with the same write-enable halves, as the copy stub). It makes
 * no call, no indirect branch, no system register write, no barrier and touches no storage, flash,
 * clock, power or interrupt register. The final `b` is a placeholder that the packager replaces
 * (after checking the exact placeholder word) by a branch to the instruction after the hook.
 *
 * Lamp: orange, green, orange, dark. Each is a counted loop of P_PHASE iterations of two
 * instructions (the stage runs about 4.4 M such iterations per second on a camera, from E5b-2).
 */
    .set P_GREEN, 0                     /* lamp green port base (pio + 64 * port) */
    .set P_RED, 8                       /* lamp red port base */
    .set P_PIN, 16                      /* 1 << pin */
    .set P_ENABLE, 24                   /* the PIO port-enable register (pio + 0x500) */
    .set P_ENABLE_GREEN, 32             /* its value for the green port: (1 << (port + 16)) | (1 << port) */
    .set P_ENABLE_RED, 40               /* and for the red port */
    .set P_MUX, 48                      /* 3 << (2 * pin + 16): the pin's two function-select bits, written as zero */
    .set P_RESTORE, 56                  /* written to +8 of both ports at the end: write-enable and set */
    .set P_PHASE, 64                    /* loop count of one phase */

    .text
    .balign 4
    .global xp5_marker_entry
    .type xp5_marker_entry, %function
xp5_marker_entry:
    mov     x20, x0                     /* the displaced instruction (the packager checks the word) */
    mrs     x21, mpidr_el1
    and     x21, x21, #0xffff           /* Aff0 and Aff1: both zero only on core 0 */
    cbnz    x21, .Lreturn
    stp     x0, x1, [sp, #-80]!
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x9, [sp, #64]
    adr     x9, .Lparams
    /* the lamp pins, as the loader's prelude prepares them (the copy stub's .Lprepare): the port
     * enable, data low, the pin's function-select bits cleared, the bit at +8 cleared, direction out */
    ldr     x2, [x9, #P_ENABLE]
    ldr     w4, [x9, #P_PIN]            /* 1 << pin */
    lsl     w5, w4, #16                 /* its write-enable bit: the dark value of the data register */
    orr     w6, w4, w5                  /* write-enable and set: the lit value, and direction out */
    ldr     w7, [x9, #P_MUX]
    ldr     w0, [x9, #P_ENABLE_GREEN]
    str     w0, [x2]
    ldr     x3, [x9, #P_GREEN]
    str     w5, [x3]
    str     w7, [x3, #12]
    str     w5, [x3, #8]
    str     w6, [x3, #4]
    ldr     w0, [x9, #P_ENABLE_RED]
    str     w0, [x2]
    ldr     x1, [x9, #P_RED]
    str     w5, [x1]
    str     w7, [x1, #12]
    str     w5, [x1, #8]
    str     w6, [x1, #4]
    /* orange */
    str     w6, [x3]
    str     w6, [x1]
    ldr     x8, [x9, #P_PHASE]
1:  sub     x8, x8, #1
    cbnz    x8, 1b
    /* green */
    str     w6, [x3]
    str     w5, [x1]
    ldr     x8, [x9, #P_PHASE]
2:  sub     x8, x8, #1
    cbnz    x8, 2b
    /* orange */
    str     w6, [x3]
    str     w6, [x1]
    ldr     x8, [x9, #P_PHASE]
3:  sub     x8, x8, #1
    cbnz    x8, 3b
    /* dark, and the bit at +8 back to what the stage's own port set-up had written (set) */
    str     w5, [x3]
    str     w5, [x1]
    ldr     w0, [x9, #P_RESTORE]
    str     w0, [x3, #8]
    str     w0, [x1, #8]
    ldp     x2, x3, [sp, #16]
    ldp     x4, x5, [sp, #32]
    ldp     x6, x7, [sp, #48]
    ldp     x8, x9, [sp, #64]
    ldp     x0, x1, [sp], #80
.Lreturn:
    .global xp5_marker_return
xp5_marker_return:
    b       .                           /* the packager's branch to the instruction after the hook */
    .size xp5_marker_entry, .-xp5_marker_entry

    .balign 8, 0
    .global xp5_marker_params
xp5_marker_params:
.Lparams:
    .global xp5_marker_p_green
xp5_marker_p_green: .quad 0
    .global xp5_marker_p_red
xp5_marker_p_red:   .quad 0
    .global xp5_marker_p_pin
xp5_marker_p_pin:   .quad 0
    .global xp5_marker_p_enable
xp5_marker_p_enable: .quad 0
    .global xp5_marker_p_enable_green
xp5_marker_p_enable_green: .quad 0
    .global xp5_marker_p_enable_red
xp5_marker_p_enable_red: .quad 0
    .global xp5_marker_p_mux
xp5_marker_p_mux:   .quad 0
    .global xp5_marker_p_restore
xp5_marker_p_restore: .quad 0
    .global xp5_marker_p_phase
xp5_marker_p_phase: .quad 0
    .global xp5_marker_end
xp5_marker_end:
