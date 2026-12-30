/* E5b-6: the named-word stub of the XP5 checked redirect, for section 6 (the OS), with a table of sixteen
 * words. It is the E5b-5 stub (exif_stub.S) with a larger table: the loader (-DXP5_HOOK) binds thirteen
 * words that make a branch at the entry of one OS function and a small program in alignment padding of the
 * OS's code; the stub does not know what the words mean, it checks and writes them. Everything below is the
 * E5b-5 text.
 *
 * The loader (loader.c, -DXP5_HOOK) writes this program into the nop padding of the stock reset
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
 *   3. checks every named word of the table in its parameter block: its address lies inside
 *      [P_DST, P_DST + P_BYTES), is word aligned, and the word in the fresh decode is the bound stock
 *      value. If any word is not, nothing is written and the decode stays as it is;
 *   4. otherwise writes the new value of every word whose new value differs from its stock value
 *      (a check-only word has the two equal and is never written), with 32-bit CPU stores, one barrier,
 *      and reads every named word back;
 *   5. if a word does not read back as its new value, writes the stock values and checks them again; if
 *      they do not read back either, the stub stops (it does not return) and says so on the lamp.
 * There is no bulk copy, no card file read and no second decode. It writes its parameter block
 * (status, counts, the load function's result), the lamp pins, its stack frame (the stage's stack)
 * and the named words of the table. It touches no flash, no configuration and nothing persistent.
 *
 * Position independent (adr and PC-relative branches only; no relocation survives linking); its
 * address is checked against the bound one on entry. Everything it needs from the update is in the
 * parameter block at the end, which the packager fills and the loader checks word for word.
 *
 * Lamp (each pulse is a counted loop, so its length depends on the speed of the stage's code):
 *   orange (red and green) steady from entry to the verdict, then
 *   named words written and read back:           green, green, green        (status 1)
 *   a named word is not its stock value:         red, green, red, green     (status 2, nothing written)
 *   written, did not read back, stock restored:  red, green, red, green, red (status 3)
 *   not the call it was bound for (argument):    red, green, red, green, red, green (status 4, stock load)
 *   written, did not read back, stock not restored: red and green alternating for ever (status 5, stops)
 */
    .set P_SELF, 0                      /* the address the stub is bound to run at */
    .set P_RETURN, 8                    /* x30 of the call: the instruction after the call it replaced */
    .set P_ID, 16                       /* x0 of the call: the section id */
    .set P_FUNC, 24                     /* the stage's section load function */
    .set P_DST, 32                      /* the destination of the section */
    .set P_BYTES, 40                    /* the section's initialized bytes: every named word lies in [dst, dst + bytes) */
    .set P_GREEN, 48                    /* green lamp port base (pio + 64 * port) */
    .set P_RED, 56                      /* red lamp port base */
    .set P_PIN, 64                      /* 1 << pin */
    .set P_PULSE, 72                    /* loop count of a pulse */
    .set P_GAP, 80                      /* loop count of a pause */
    .set P_ENABLE, 88                   /* the PIO port-enable register (pio + 0x500) */
    .set P_ENABLE_GREEN, 96             /* its value for the green port: (1 << (port + 16)) | (1 << port) */
    .set P_ENABLE_RED, 104              /* and for the red port */
    .set P_MUX, 112                     /* 3 << (2 * pin + 16): the pin's two function-select bits, written as zero */
    .set P_RESTORE, 120                 /* written to +8 of both ports at the exit: the stage's own state */
    .set P_COUNT, 128                   /* the number of named words (1 to 16) */
    .set P_TABLE, 136                   /* sixteen entries of 16 bytes: address (64 bits), stock word, new word */
    .set OUT_STATUS, 392                /* 1 written, 2 a word differs, 3 restored, 4 not the bound call, 5 stopped */
    .set OUT_BAD, 400                   /* the number of named words that were not as bound at the last check */
    .set OUT_RESULT, 408                /* the load function's return value */
    .set OUT_WRITTEN, 416               /* the number of words stored */

    .text
    .balign 4
    .global xp5_hook_entry
    .type xp5_hook_entry, %function
xp5_hook_entry:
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
    mov     x2, #8                      /* every named word of the fresh decode against its stock value */
    bl      .Lcheck
    str     x0, [x19, #OUT_BAD]
    mov     w23, #2                     /* status 2: the decode is not what was bound; nothing is written */
    cbnz    x0, .Lreport
    mov     x2, #12                     /* the new words, with the CPU */
    bl      .Lstore
    str     x0, [x19, #OUT_WRITTEN]
    mov     x2, #12                     /* each named word as its new value */
    bl      .Lcheck
    str     x0, [x19, #OUT_BAD]
    mov     w23, #3                     /* status 3: did not read back; the stock words go back */
    cbnz    x0, .Lundo
    mov     w9, #1                      /* status 1: the named words were written and read back */
    str     x9, [x19, #OUT_STATUS]
    mov     w24, #3                     /* three green pulses */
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
.Lundo:                                 /* status 3: the stock words again, then check them */
    mov     x2, #8
    bl      .Lstore
    mov     x2, #8
    bl      .Lcheck
    str     x0, [x19, #OUT_BAD]
    mov     w23, #5                     /* status 5: neither the new words nor the stock ones; stop */
    cbnz    x0, .Lreport
    mov     w23, #3
.Lreport:
    str     x23, [x19, #OUT_STATUS]     /* = 2, 3, 4 or 5 */
    add     w24, w23, #2                /* pulses: 4, 5 or 6, red and green in turn, red first; for ever for 5 */
    cmp     w23, #5
    csinv   w24, w24, wzr, ne
    mov     w25, #0
1:  and     w26, w25, #1
    eor     w1, w26, #1                 /* red on the even pulses */
    mov     w0, w26                     /* green on the odd ones */
    bl      .Lpulse
    add     w25, w25, #1
    cmp     w25, w24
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
    .size xp5_hook_entry, .-xp5_hook_entry

/* The table check: x0 = 0 when the count is 1 to 16 and every entry's address is word aligned and lies inside
 * [dst, dst + bytes) and the word there is the entry's word at byte offset x2 of the entry (8: its stock word,
 * 12: its new word); else the number of entries that are not (at least 1). Reads only. Clobbers x0 to x9. */
.Lcheck:
    ldr     x1, [x19, #P_COUNT]
    sub     x9, x1, #1
    cmp     x9, #15
    b.hi    9f                          /* a count of 0 or more than 8 */
    add     x3, x19, #P_TABLE
    ldr     x4, [x19, #P_DST]
    ldr     x5, [x19, #P_BYTES]
    add     x5, x4, x5
    sub     x5, x5, #4                  /* the last word's address */
    mov     x0, #0
1:  ldr     x6, [x3]
    ldr     w7, [x3, x2]
    cmp     x6, x4
    b.lo    2f
    cmp     x6, x5
    b.hi    2f
    tst     x6, #3
    b.ne    2f
    ldr     w8, [x6]
    cmp     w8, w7
    b.eq    3f
2:  add     x0, x0, #1
3:  add     x3, x3, #16
    subs    x1, x1, #1
    b.ne    1b
    ret
9:  mov     x0, #1
    ret

/* Store, for every entry whose new word differs from its stock word, its word at byte offset x2 (12: the new
 * word, 8: the stock word back) with a 32-bit store; one barrier at the end. x0 = the number stored. The
 * table was checked just before. Clobbers x0 to x8. */
.Lstore:
    ldr     x1, [x19, #P_COUNT]
    add     x3, x19, #P_TABLE
    mov     x0, #0
1:  ldr     x6, [x3]
    ldp     w7, w8, [x3, #8]
    cmp     w7, w8
    b.eq    2f
    ldr     w7, [x3, x2]
    str     w7, [x6]
    add     x0, x0, #1
2:  add     x3, x3, #16
    subs    x1, x1, #1
    b.ne    1b
    dsb     sy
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
    .global xp5_hook_params
xp5_hook_params:
.Lparams:
    .global xp5_hook_p_self
xp5_hook_p_self:      .quad 0
    .global xp5_hook_p_return
xp5_hook_p_return:    .quad 0
    .global xp5_hook_p_id
xp5_hook_p_id:        .quad 0
    .global xp5_hook_p_func
xp5_hook_p_func:      .quad 0
    .global xp5_hook_p_dst
xp5_hook_p_dst:       .quad 0
    .global xp5_hook_p_bytes
xp5_hook_p_bytes:     .quad 0
    .global xp5_hook_p_green
xp5_hook_p_green:     .quad 0
    .global xp5_hook_p_red
xp5_hook_p_red:       .quad 0
    .global xp5_hook_p_pin
xp5_hook_p_pin:       .quad 0
    .global xp5_hook_p_pulse
xp5_hook_p_pulse:     .quad 0
    .global xp5_hook_p_gap
xp5_hook_p_gap:       .quad 0
    .global xp5_hook_p_enable
xp5_hook_p_enable:    .quad 0
    .global xp5_hook_p_enable_green
xp5_hook_p_enable_green: .quad 0
    .global xp5_hook_p_enable_red
xp5_hook_p_enable_red: .quad 0
    .global xp5_hook_p_mux
xp5_hook_p_mux:       .quad 0
    .global xp5_hook_p_restore
xp5_hook_p_restore:   .quad 0
    .global xp5_hook_p_count
xp5_hook_p_count:     .quad 0
    .global xp5_hook_p_table
xp5_hook_p_table:     .space 256
    .global xp5_hook_out_status
xp5_hook_out_status:  .quad 0
    .global xp5_hook_out_bad
xp5_hook_out_bad:     .quad 0
    .global xp5_hook_out_result
xp5_hook_out_result:  .quad 0
    .global xp5_hook_out_written
xp5_hook_out_written: .quad 0
    .global xp5_hook_end
xp5_hook_end:
