/* Runs in the reset stage's NOP padding instead of its section 4 decode call: it runs the stock
 * decode, puts the stock call word back, and applies the patch list only when the list and every
 * expected old word match. With the lamp flag it then shows the result on the status lamp.
 * Position independent; the loader fills the literals. */
    .section .rodata.sdb2_stub, "a", %progbits
    .balign 8
    .global sdb2_stub
    .global sdb2_stub_literals
    .global sdb2_stub_end
sdb2_stub:
    stp x29, x30, [sp, #-48]!
    mov x29, sp
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    ldr x16, .Ldecode
    blr x16                         /* the caller's arguments pass through */
    mov x19, x0
    ldr x1, .Lcall_site
    ldr w2, .Lcall_word
    str w2, [x1]
    dc cvac, x1
    dsb sy
    ic ialluis
    dsb sy
    isb

    ldr x3, .Llist
    ldr w4, [x3]
    movz w5, #0x4d46
    movk w5, #0x4c50, lsl #16       /* 'FMPL' */
    cmp w4, w5
    b.ne .Ldone                     /* no list: leave its memory alone */
    ldr w4, [x3, #4]                /* count */
    ldr w5, .Lmax_count
    cmp w4, w5
    b.hi .Lrefuse
    /* CRC-32 of the entries, a word at a time. */
    mov w6, #-1
    movz w5, #0x8320
    movk w5, #0xedb8, lsl #16
    add x7, x3, #16
    add w8, w4, w4, lsl #1          /* three words an entry */
.Lcrc_word:
    cbz w8, .Lcrc_done
    ldr w9, [x7], #4
    eor w6, w6, w9
    mov w10, #32
.Lcrc_bit:
    and w11, w6, #1
    neg w11, w11
    and w11, w11, w5
    eor w6, w11, w6, lsr #1
    subs w10, w10, #1
    b.ne .Lcrc_bit
    sub w8, w8, #1
    b .Lcrc_word
.Lcrc_done:
    mvn w6, w6
    ldr w9, [x3, #8]
    cmp w6, w9
    b.ne .Lrefuse
    /* Every old word first. */
    ldr x12, .Lsection_first
    ldr x13, .Lsection_last
    add x7, x3, #16
    mov w8, w4
.Lverify:
    cbz w8, .Lapply
    ldr w9, [x7]                    /* address */
    tst w9, #3
    b.ne .Lrefuse
    cmp x9, x12
    b.lo .Lrefuse
    cmp x9, x13
    b.hi .Lrefuse
    ldr w10, [x7, #4]
    ldr w11, [x9]
    cmp w10, w11
    b.ne .Lrefuse
    add x7, x7, #12
    sub w8, w8, #1
    b .Lverify
.Lapply:
    add x7, x3, #16
    mov w8, w4
.Lwrite:
    cbz w8, .Lwritten
    ldr w9, [x7]
    ldr w10, [x7, #8]
    str w10, [x9]
    dc cvac, x9
    add x7, x7, #12
    sub w8, w8, #1
    b .Lwrite
.Lwritten:
    mov w9, #1                      /* SDB2_LIST_APPLIED */
    b .Lstatus
.Lrefuse:
    mov w9, #2                      /* SDB2_LIST_REFUSED */
.Lstatus:
    str w9, [x3, #12]
    add x3, x3, #12
    dc cvac, x3
    dsb sy
    ic ialluis
    dsb sy
    isb

    /* The lamp: applied (w9 = 1) is orange, refused is red. */
    ldr w0, .Lflags
    tbz w0, #0, .Ldone              /* SDB2_FLAG_LAMP */
    ldr x20, .Llamp_pio
    ldr w1, .Llamp_pin
    mov w2, #1
    lsl w2, w2, w1                  /* the pin's bit */
    lsl w21, w2, #16                /* its write enable: written alone, the pin goes low */
    orr w2, w2, w21
    cmp w9, #1
    csel w22, w2, w21, eq           /* green: on when applied */
    mov w21, w2                     /* red: on either way */
    /* The pins, as the loader prepares them, in case the stage set the ports up again. */
    add w3, w1, w1
    mov w4, #3
    lsl w4, w4, w3
    lsl w4, w4, #16                 /* +12: clear the pin's function select */
    lsl w5, w2, #16                 /* +8: clear; the write enable of an enable bit */
    ldr w6, .Llamp_green
    bl .Llamp_prepare
    ldr w6, .Llamp_red
    bl .Llamp_prepare
    /* x6, x7: the data registers of the two ports. */
    ldr w6, .Llamp_green
    ldr w7, .Llamp_red
    add x6, x20, x6, lsl #6
    add x7, x20, x7, lsl #6
    stp x6, x7, [sp, #-16]!
    /* The setup's counted delay, if SRAM still holds it; otherwise the lamp stays on. */
    ldr x1, .Ldelay
    mov w2, #0
    mov w3, #16                     /* SDB2_DELAY_CHECK_WORDS */
.Lsum:
    ldr w4, [x1], #4
    add w2, w2, w4
    subs w3, w3, #1
    b.ne .Lsum
    ldr w3, .Ldelay_sum
    cmp w2, w3
    b.ne .Lsteady
    mov w20, #3
.Lblink:
    ldp x6, x7, [sp]
    str w22, [x6]
    str w21, [x7]
    dsb sy
    movz w0, #0xa120
    movk w0, #0x7, lsl #16          /* 500000 us */
    ldr x16, .Ldelay
    blr x16
    ldp x6, x7, [sp]
    ldr w1, .Llamp_pin
    mov w2, #0x10000
    lsl w2, w2, w1
    str w2, [x6]
    str w2, [x7]
    dsb sy
    movz w0, #0xa120
    movk w0, #0x7, lsl #16
    ldr x16, .Ldelay
    blr x16
    subs w20, w20, #1
    b.ne .Lblink
    add sp, sp, #16
    b .Ldone
.Lsteady:
    ldp x6, x7, [sp], #16
    str w22, [x6]
    str w21, [x7]
    dsb sy
.Ldone:
    mov x0, x19
    ldp x19, x20, [sp, #16]
    ldp x21, x22, [sp, #32]
    ldp x29, x30, [sp], #48
    ret

/* Port w6: enable it, drive the pin low, clear its function and +8, direction out. Uses w4, w5,
 * w2 (enable and set), x20 (the PIO); clobbers x6, x7. */
.Llamp_prepare:
    mov w7, #0x10001
    lsl w7, w7, w6
    str w7, [x20, #0x500]
    add x6, x20, x6, lsl #6
    str w5, [x6]                    /* data low */
    str w4, [x6, #12]
    str w5, [x6, #8]
    str w2, [x6, #4]
    ret
    .balign 8
sdb2_stub_literals:
.Ldecode:        .quad 0
.Lcall_site:     .quad 0
.Llist:          .quad 0
.Lsection_first: .quad 0
.Lsection_last:  .quad 0
.Llamp_pio:      .quad 0
.Ldelay:         .quad 0
.Lcall_word:     .word 0
.Lmax_count:     .word 0
.Lflags:         .word 0
.Ldelay_sum:     .word 0
.Llamp_green:    .word 0
.Llamp_red:      .word 0
.Llamp_pin:      .word 0
.Lreserved:      .word 0
sdb2_stub_end:
