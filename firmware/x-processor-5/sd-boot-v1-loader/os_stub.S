/* E5b-4: the section-6 stub of the XP5 checked redirect.
 *
 * The loader (loader.c, -DXP5_OS) writes this program into the nop padding of the stock reset
 * stage in RAM 0 and replaces the stage's call that loads the OS section (`bl load`, with w0 = 6)
 * by a `bl` to the first instruction below. The stage then runs it on core 0 at EL3 with the MMU
 * and caches off, with the arguments of the call it replaced:
 *     x0 = the section id (6), x30 = return into the stage.
 * The section is stored compressed in the flash and decoded by a hardware engine into the stage's
 * DRAM destination; the stage's own load function does that and is not changed. This stub
 *   1. checks that it runs where it was built to run, and is entered from the call it was bound
 *      to (otherwise it makes the stock call and does nothing else);
 *   2. calls the stage's own load function, so that the hardware decode of this unit's flash is in
 *      the destination exactly as on a stock boot;
 *   3. compares the destination (the hardware decode) with the DRAM copy the card supplied, word
 *      for word, over the bound number of bytes. On any difference it leaves the destination as
 *      the decode made it and says so on the lamp;
 *   4. otherwise copies the DRAM copy over the destination with the stage's own copy function (in
 *      chunks) and compares the destination with the DRAM copy again; if that differs it calls the
 *      stage's load function once more, which decodes the flash into the destination again, and
 *      says so on the lamp;
 *   5. shows which path it took on the lamp and leaves a status word in its parameter block.
 * It writes its parameter block, the lamp pins and its stack frame (the stage's stack); the stage's
 * own functions write the destination. It touches no flash, no configuration and nothing
 * persistent. It returns with the destination holding either the decode's bytes or the DRAM copy,
 * which at that point were compared equal word for word.
 *
 * Position independent (adr and PC-relative branches only; no relocation survives linking); its
 * address is checked against the bound one on entry. Everything it needs from the update is in the
 * parameter block at the end, which the packager fills and the loader checks.
 *
 * Lamp (each pulse is a counted loop, so its length depends on the speed of the stage's code):
 *   orange (red and green) steady from entry to the verdict, then
 *   verified, card copy written:              two green pulses       (status 1)
 *   card copy differed from the decode:       four red pulses        (status 2, decode left in place)
 *   destination differed after the copy:     five red pulses        (status 3, decoded again)
 *   not the call it was bound for (argument): six red pulses, no orange before (status 4, stock load)
 */
    .set P_SELF, 0                      /* the address the stub is bound to run at */
    .set P_RETURN, 8                    /* x30 of the call: the instruction after the call it replaced */
    .set P_ID, 16                       /* x0 of the call: the section id */
    .set P_FUNC, 24                     /* the stage's section load function */
    .set P_DST, 32                      /* the destination of the section */
    .set P_BYTES, 40                    /* the bytes compared and copied (a multiple of 16) */
    .set P_DRAM, 48                     /* the DRAM copy */
    .set P_COPY, 56                     /* the stage's copy function */
    .set P_CHUNK, 64                    /* bytes per call of the copy function */
    .set P_GREEN, 72                    /* green lamp port base (pio + 64 * port) */
    .set P_RED, 80                      /* red lamp port base */
    .set P_PIN, 88                      /* 1 << pin */
    .set P_PULSE, 96                    /* loop count of a pulse */
    .set P_GAP, 104                     /* loop count of a pause */
    .set P_ENABLE, 112                  /* the PIO port-enable register (pio + 0x500) */
    .set P_ENABLE_GREEN, 120            /* its value for the green port: (1 << (port + 16)) | (1 << port) */
    .set P_ENABLE_RED, 128              /* and for the red port */
    .set P_MUX, 136                     /* 3 << (2 * pin + 16): the pin's two function-select bits, written as zero */
    .set P_RESTORE, 144                 /* written to +8 of both ports at the exit: the stage's own state */
    .set OUT_STATUS, 152                /* 1 verified, 2 card copy differs, 3 destination differs, 4 not the bound call */
    .set OUT_DIFF1, 160                 /* first comparison: 0 equal, else bytes up to the end of the first differing 16 */
    .set OUT_DIFF2, 168                 /* second comparison, as above */
    .set OUT_RESULT, 176                /* the load function's return value */

    .text
    .balign 4
    .global xp5_os_entry
    .type xp5_os_entry, %function
xp5_os_entry:
.Lentry:
    adr     x17, .Lparams               /* local labels: no relocation is left for a linker */
    adr     x16, .Lentry
    ldr     x9, [x17, #P_SELF]
    cmp     x16, x9
    b.ne    .Lstock                     /* not at its bound address: the stock call, nothing else */
    ldr     x9, [x17, #P_RETURN]
    cmp     x30, x9
    b.ne    .Lstock                     /* not entered from the call it was built for: the stock call */
    stp     x29, x30, [sp, #-80]!
    mov     x29, sp
    stp     x19, x20, [sp, #16]
    stp     x21, x22, [sp, #32]
    stp     x23, x24, [sp, #48]
    stp     x25, x26, [sp, #64]
    mov     x19, x17                    /* parameter block */
    mov     x20, x0                     /* the section id as the stage passed it */
    ldr     x9, [x19, #P_ID]
    cmp     x0, x9
    mov     w23, #4                     /* status 4: the argument is not the bound one */
    bl      .Lprepare                   /* (.Lprepare keeps the flags) */
    b.ne    .Lstockcall
    mov     w0, #1                      /* orange while it works */
    mov     w1, #1
    bl      .Llamp
    ldr     x16, [x19, #P_FUNC]         /* the stage's own load: the hardware decode into the destination */
    mov     x0, x20
    blr     x16
    mov     x20, x0
    str     x0, [x19, #OUT_RESULT]
    ldr     x0, [x19, #P_DST]           /* the decode against the card's copy, word for word */
    ldr     x1, [x19, #P_DRAM]
    ldr     x2, [x19, #P_BYTES]
    bl      .Lcompare
    str     x0, [x19, #OUT_DIFF1]
    mov     w23, #2                     /* status 2: the card's copy is not the decode */
    cbnz    x0, .Lreport                /* leave the decode where it is */
    bl      .Lcopy                      /* the card's copy over the destination */
    ldr     x0, [x19, #P_DST]
    ldr     x1, [x19, #P_DRAM]
    ldr     x2, [x19, #P_BYTES]
    bl      .Lcompare
    str     x0, [x19, #OUT_DIFF2]
    mov     w23, #3                     /* status 3: the destination is not the card's copy after the copy */
    cbnz    x0, .Lredo
    mov     w9, #1                      /* status 1: verified, the card's copy was written */
    str     x9, [x19, #OUT_STATUS]
    mov     w24, #2                     /* two green pulses */
1:  mov     w0, #1
    mov     w1, #0
    bl      .Lpulse
    subs    w24, w24, #1
    b.ne    1b
    b       .Ldone
.Lstockcall:                            /* status 4: not the bound argument; the stage's load as it was called */
    ldr     x16, [x19, #P_FUNC]
    mov     x0, x20
    blr     x16
    mov     x20, x0
    str     x0, [x19, #OUT_RESULT]
    b       .Lreport
.Lredo:                                 /* status 3: decode the flash into the destination again */
    ldr     x16, [x19, #P_FUNC]
    ldr     x0, [x19, #P_ID]
    blr     x16
    mov     x20, x0
    str     x0, [x19, #OUT_RESULT]
.Lreport:
    str     x23, [x19, #OUT_STATUS]     /* = 2, 3 or 4 */
    add     w24, w23, #2                /* red pulses: 4, 5 or 6 */
1:  mov     w0, #0
    mov     w1, #1
    bl      .Lpulse
    subs    w24, w24, #1
    b.ne    1b
.Ldone:
    bl      .Lrestore
    mov     x0, x20
    ldp     x25, x26, [sp, #64]
    ldp     x23, x24, [sp, #48]
    ldp     x21, x22, [sp, #32]
    ldp     x19, x20, [sp, #16]
    ldp     x29, x30, [sp], #80
    ret
.Lstock:
    ldr     x16, [x17, #P_FUNC]         /* the call the stage would have made */
    br      x16
    .size xp5_os_entry, .-xp5_os_entry

/* Compare x2 bytes (a non-zero multiple of 16) at x0 and at x1 with 64-bit loads. Returns x0 = 0
 * when equal, else the number of bytes up to the end of the first differing 16. Clobbers x1 to x7
 * and x9. */
.Lcompare:
    mov     x9, x0
    add     x2, x0, x2
1:  ldp     x4, x5, [x0], #16
    ldp     x6, x7, [x1], #16
    eor     x4, x4, x6
    eor     x5, x5, x7
    orr     x4, x4, x5
    cbnz    x4, 2f
    cmp     x0, x2
    b.ne    1b
    mov     x0, #0
    ret
2:  sub     x0, x0, x9
    ret

/* Copy P_BYTES bytes from the DRAM copy to the destination with the stage's copy function, P_CHUNK
 * bytes (at most) per call. Clobbers x0 to x9, x16, x21, x22, x24 to x26. */
.Lcopy:
    mov     x25, x30
    ldr     x21, [x19, #P_DST]
    ldr     x22, [x19, #P_DRAM]
    ldr     x26, [x19, #P_BYTES]
1:  ldr     x9, [x19, #P_CHUNK]
    cmp     x26, x9
    csel    x24, x26, x9, lo            /* this call's bytes */
    mov     x0, x21
    mov     x1, x22
    mov     x2, x24
    mov     x3, #0
    ldr     x16, [x19, #P_COPY]
    blr     x16
    add     x21, x21, x24
    add     x22, x22, x24
    subs    x26, x26, x24
    b.ne    1b
    ret     x25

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
    .global xp5_os_params
xp5_os_params:
.Lparams:
    .global xp5_os_p_self
xp5_os_p_self:      .quad 0
    .global xp5_os_p_return
xp5_os_p_return:    .quad 0
    .global xp5_os_p_id
xp5_os_p_id:        .quad 0
    .global xp5_os_p_func
xp5_os_p_func:      .quad 0
    .global xp5_os_p_dst
xp5_os_p_dst:       .quad 0
    .global xp5_os_p_bytes
xp5_os_p_bytes:     .quad 0
    .global xp5_os_p_dram
xp5_os_p_dram:      .quad 0
    .global xp5_os_p_copy
xp5_os_p_copy:      .quad 0
    .global xp5_os_p_chunk
xp5_os_p_chunk:     .quad 0
    .global xp5_os_p_green
xp5_os_p_green:     .quad 0
    .global xp5_os_p_red
xp5_os_p_red:       .quad 0
    .global xp5_os_p_pin
xp5_os_p_pin:       .quad 0
    .global xp5_os_p_pulse
xp5_os_p_pulse:     .quad 0
    .global xp5_os_p_gap
xp5_os_p_gap:       .quad 0
    .global xp5_os_p_enable
xp5_os_p_enable:    .quad 0
    .global xp5_os_p_enable_green
xp5_os_p_enable_green: .quad 0
    .global xp5_os_p_enable_red
xp5_os_p_enable_red: .quad 0
    .global xp5_os_p_mux
xp5_os_p_mux:       .quad 0
    .global xp5_os_p_restore
xp5_os_p_restore:   .quad 0
    .global xp5_os_out_status
xp5_os_out_status:  .quad 0
    .global xp5_os_out_diff1
xp5_os_out_diff1:   .quad 0
    .global xp5_os_out_diff2
xp5_os_out_diff2:   .quad 0
    .global xp5_os_out_result
xp5_os_out_result:  .quad 0
    .global xp5_os_end
xp5_os_end:
