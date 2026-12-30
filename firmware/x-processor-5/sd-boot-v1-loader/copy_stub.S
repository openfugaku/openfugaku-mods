/* E5b-2: the copy stub of the XP5 checked redirect.
 *
 * The loader (loader.c, -DXP5_COPY_STUB) writes this program into the nop padding of the stock
 * reset stage in RAM 0 and replaces the stage's copy call of section 0 (`bl copy`) by a `bl` to the
 * first instruction below. The stage then runs it on core 0 at EL3 with the MMU and caches off,
 * with the arguments of the call it replaced:
 *     x0 = destination, x1 = source in the flash, x2 = bytes, x3 = 0, x30 = return into the stage.
 * It
 *   1. checks that it runs where it was built to run and that the call is the one it was bound for;
 *   2. takes the CRC-32 of the DRAM copy at this moment and compares it with the bound CRC-32;
 *   3. copies from the DRAM copy with the stage's own copy function and takes the CRC-32 of the
 *      destination, which must be the same bound CRC-32 (the copy equals the flash's bytes);
 *   4. on any difference, copies from the flash with the stage's own copy function, i.e. does what
 *      the stock call does (the flash source is the argument the stage passed);
 *   5. shows which path it took on the lamp and leaves a status word in its parameter block.
 * It writes nothing but its own parameter block, the lamp pins and its stack frame (the stage's
 * stack), and the copy function writes the destination. It touches no flash, no configuration and
 * nothing persistent.
 *
 * Position independent (adr and PC-relative branches only; no relocation survives linking); its
 * address is checked against the bound one on entry. Everything it needs from the update is in the
 * parameter block at the end, which the packager fills.
 *
 * The lamp pins: the stage's own port set-up has run by now (it rewrites every PIO port register of
 * the SoC to its default), so the stub first writes the same five register groups per pin that the
 * loader's prelude writes (port enable, data low, function select, the bit at +8, direction out),
 * which is the state in which the lamp has shown the loader's patterns on a camera. Of those only
 * the bit at +8 differs from what the stage wrote (the stage sets it, the prelude clears it), so the
 * stub sets it again at its exit and the OS inherits the stage's own state.
 *
 * If it is entered with a return address other than the bound one (the instruction after the call
 * it replaced) it stops in a loop before doing anything: that is not the call it was built for.
 *
 * Lamp (each pulse is a counted loop, so its length depends on the speed of the stage's code; the
 * counts of pulses and the colours are what matter):
 *   orange (red and green) steady while it verifies, then
 *   verified, DRAM path used:           one green pulse
 *   DRAM copy differed at the use:      one red pulse   (status 2, copied from the flash)
 *   destination differed after the copy: two red pulses (status 3, copied again from the flash)
 *   arguments differ from the binding:  three red pulses (status 4, copied from the flash; no orange)
 */
/* Offsets in the parameter block (8 bytes each; the last four are the stub's outputs). */
    .set P_SELF, 0                      /* the address the stub is bound to run at */
    .set P_DST, 8                       /* x0 of the call: destination */
    .set P_FLASH, 16                    /* x1 of the call: the flash source */
    .set P_BYTES, 24                    /* x2 of the call: bytes */
    .set P_DRAM, 32                     /* the DRAM copy */
    .set P_CRC, 40                      /* CRC-32 of the bytes, source and destination */
    .set P_COPY, 48                     /* the stage's copy function */
    .set P_GREEN, 56                    /* green lamp port base (pio + 64 * port) */
    .set P_RED, 64                      /* red lamp port base */
    .set P_PIN, 72                      /* 1 << pin */
    .set P_PULSE, 80                    /* loop count of a pulse */
    .set P_GAP, 88                      /* loop count of a pause */
    .set P_ENABLE, 96                   /* the PIO port-enable register (pio + 0x500) */
    .set P_ENABLE_GREEN, 104            /* its value for the green port: (1 << (port + 16)) | (1 << port) */
    .set P_ENABLE_RED, 112              /* and for the red port */
    .set P_MUX, 120                     /* 3 << (2 * pin + 16): the pin's two function-select bits, written as zero */
    .set P_RETURN, 128                  /* x30 of the call: the instruction after the call it replaced */
    .set P_RESTORE, 136                 /* written to +8 of both ports at the exit: write-enable and set, the stage's own state */
    .set OUT_STATUS, 144                /* 1 verified, 2 source, 3 destination, 4 arguments */
    .set OUT_SRC_CRC, 152               /* CRC-32 of the DRAM copy at the use */
    .set OUT_DST_CRC, 160               /* CRC-32 of the destination after the DRAM copy */
    .set OUT_RESULT, 168                /* the copy function's return value for the DRAM copy */

    .text
    .balign 4
    .global xp5_stub_entry
    .type xp5_stub_entry, %function
xp5_stub_entry:
.Lentry:
    adr     x17, .Lparams               /* local labels: no relocation is left for a linker */
    adr     x16, .Lentry
    ldr     x9, [x17, #P_SELF]
    cmp     x16, x9
    b.ne    .Lstock                     /* not at its bound address: the stock call, nothing else */
    ldr     x9, [x17, #P_RETURN]
    cmp     x30, x9
    b.ne    .Lhang                      /* not entered from the call it was built for: stop before touching anything */
    stp     x29, x30, [sp, #-64]!
    mov     x29, sp
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    stp     x23, x24, [sp, #48]
    mov     x19, x17                    /* parameter block */
    mov     x20, x0                     /* destination */
    mov     x21, x1                     /* flash source */
    mov     x22, x2                     /* bytes */
    ldp     x9, x10, [x19, #P_DST]      /* p_dst, p_flash */
    ldr     x11, [x19, #P_BYTES]
    cmp     x0, x9
    ccmp    x1, x10, #0, eq
    ccmp    x2, x11, #0, eq
    ccmp    x3, #0, #0, eq
    mov     w23, #4                     /* status 4: the arguments are not the bound ones */
    bl      .Lprepare                   /* (.Lprepare keeps the flags) */
    b.ne    .Lfallback
    mov     w0, #1                      /* orange while verifying */
    mov     w1, #1
    bl      .Llamp
    ldr     x0, [x19, #P_DRAM]
    mov     x1, x22
    bl      .Lcrc
    str     x0, [x19, #OUT_SRC_CRC]
    ldr     x9, [x19, #P_CRC]
    cmp     x0, x9
    mov     w23, #2                     /* status 2: the DRAM copy is not the bound bytes now */
    b.ne    .Lfallback
    ldr     x16, [x19, #P_COPY]         /* the stage's own copy function */
    mov     x0, x20
    ldr     x1, [x19, #P_DRAM]
    mov     x2, x22
    mov     x3, #0
    blr     x16
    str     x0, [x19, #OUT_RESULT]
    mov     x0, x20
    mov     x1, x22
    bl      .Lcrc
    str     x0, [x19, #OUT_DST_CRC]
    ldr     x9, [x19, #P_CRC]
    cmp     x0, x9
    mov     w23, #3                     /* status 3: the destination is not the bound bytes */
    b.ne    .Lfallback
    mov     w9, #1                      /* status 1: verified, the DRAM path was used */
    str     x9, [x19, #OUT_STATUS]
    mov     w0, #1
    mov     w1, #0
    bl      .Lpulse
    b       .Ldone
.Lfallback:
    str     x23, [x19, #OUT_STATUS]     /* = 2, 3 or 4 */
    ldr     x16, [x19, #P_COPY]
    mov     x0, x20                     /* the stock call: destination, flash source, bytes, 0 */
    mov     x1, x21
    mov     x2, x22
    mov     x3, #0
    blr     x16
    sub     w24, w23, #1                /* red pulses: 1, 2 or 3 */
1:  mov     w0, #0
    mov     w1, #1
    bl      .Lpulse
    subs    w24, w24, #1
    b.ne    1b
.Ldone:
    bl      .Lrestore
    ldp     x23, x24, [sp, #48]
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #64
    ret
.Lstock:
    ldr     x16, [x17, #P_COPY]         /* the call the stage would have made */
    br      x16
.Lhang:
    b       .Lhang
    .size xp5_stub_entry, .-xp5_stub_entry

/* CRC-32 (IEEE, reflected, zlib's) of x1 bytes (a non-zero multiple of 4) at x0, read with 32-bit
 * loads. Result in w0. Clobbers x1 to x6. */
.Lcrc:
    mov     w2, #-1
    movz    w5, #0x8320
    movk    w5, #0xedb8, lsl #16
    add     x1, x0, x1
2:  ldr     w3, [x0], #4
    eor     w2, w2, w3
    mov     w4, #4
3:  .rept 8
    tst     w2, #1
    lsr     w2, w2, #1
    eor     w6, w2, w5
    csel    w2, w6, w2, ne
    .endr
    subs    w4, w4, #1
    b.ne    3b
    cmp     x0, x1
    b.ne    2b
    mvn     w0, w2
    ret

/* The lamp pins, as the loader's prelude prepares them (prepare_lamp, green then red): the port
 * enable, data low, the pin's function-select bits cleared, the bit at +8 cleared, direction out.
 * Every register takes a write-enable half (bit + 16), so only the pin's own bits change. Preserves
 * the flags. Clobbers x2 to x7. */
.Lprepare:
    ldr     x2, [x19, #P_ENABLE]
    ldr     w4, [x19, #P_PIN]           /* 1 << pin */
    lsl     w5, w4, #16                 /* its write-enable bit */
    orr     w6, w4, w5                  /* write-enable and set: direction out */
    ldr     w7, [x19, #P_MUX]
    ldr     w3, [x19, #P_ENABLE_GREEN]
    str     w3, [x2]
    ldr     x3, [x19, #P_GREEN]
    str     w5, [x3]
    str     w7, [x3, #12]
    str     w5, [x3, #8]
    str     w6, [x3, #4]
    ldr     w3, [x19, #P_ENABLE_RED]
    str     w3, [x2]
    ldr     x3, [x19, #P_RED]
    str     w5, [x3]
    str     w7, [x3, #12]
    str     w5, [x3, #8]
    str     w6, [x3, #4]
    ret

/* At the exit: the bit at +8 that .Lprepare cleared goes back to what the stage's own port set-up had
 * written (set), so that the OS inherits the stage's state. Clobbers x2 to x4. */
.Lrestore:
    ldr     w4, [x19, #P_RESTORE]
    ldp     x2, x3, [x19, #P_GREEN]
    str     w4, [x2, #8]
    str     w4, [x3, #8]
    ret

/* The lamp: w0 = green on, w1 = red on, as the prelude's show() writes the two pins. */
.Llamp:
    ldp     x2, x3, [x19, #P_GREEN]     /* the PIO port registers */
    ldr     w4, [x19, #P_PIN]
    lsl     w5, w4, #16                 /* the write-enable bit of the pin */
    cmp     w0, #0
    csel    w6, w4, wzr, ne
    orr     w6, w6, w5
    str     w6, [x2]
    cmp     w1, #0
    csel    w6, w4, wzr, ne
    orr     w6, w6, w5
    str     w6, [x3]
    ret

/* One pulse in the colour w0 (green), w1 (red), then dark and a pause. Clobbers x2 to x8. */
.Lpulse:
    mov     x7, x30
    bl      .Llamp
    ldr     x8, [x19, #P_PULSE]
4:  subs    x8, x8, #1
    b.ne    4b
    mov     w0, #0
    mov     w1, #0
    bl      .Llamp
    ldr     x8, [x19, #P_GAP]
5:  subs    x8, x8, #1
    b.ne    5b
    ret     x7

    .balign 8
    .global xp5_stub_params
xp5_stub_params:
.Lparams:
    .global xp5_stub_p_self
xp5_stub_p_self:    .quad 0
    .global xp5_stub_p_dst
xp5_stub_p_dst:     .quad 0
    .global xp5_stub_p_flash
xp5_stub_p_flash:   .quad 0
    .global xp5_stub_p_bytes
xp5_stub_p_bytes:   .quad 0
    .global xp5_stub_p_dram
xp5_stub_p_dram:    .quad 0
    .global xp5_stub_p_crc
xp5_stub_p_crc:     .quad 0
    .global xp5_stub_p_copy
xp5_stub_p_copy:    .quad 0
    .global xp5_stub_p_green
xp5_stub_p_green:   .quad 0
    .global xp5_stub_p_red
xp5_stub_p_red:     .quad 0
    .global xp5_stub_p_pin
xp5_stub_p_pin:     .quad 0
    .global xp5_stub_p_pulse
xp5_stub_p_pulse:   .quad 0
    .global xp5_stub_p_gap
xp5_stub_p_gap:     .quad 0
    .global xp5_stub_p_enable
xp5_stub_p_enable:  .quad 0
    .global xp5_stub_p_enable_green
xp5_stub_p_enable_green: .quad 0
    .global xp5_stub_p_enable_red
xp5_stub_p_enable_red: .quad 0
    .global xp5_stub_p_mux
xp5_stub_p_mux:     .quad 0
    .global xp5_stub_p_return
xp5_stub_p_return:  .quad 0
    .global xp5_stub_p_restore
xp5_stub_p_restore: .quad 0
    .global xp5_stub_out_status
xp5_stub_out_status: .quad 0
    .global xp5_stub_out_src_crc
xp5_stub_out_src_crc: .quad 0
    .global xp5_stub_out_dst_crc
xp5_stub_out_dst_crc: .quad 0
    .global xp5_stub_out_result
xp5_stub_out_result: .quad 0
    .global xp5_stub_end
xp5_stub_end:
