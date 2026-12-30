/* Entry for a body whose redirect is the stock stage-2 copy loop's `bne`.
 *
 * The loop has copied 32 bytes and lr still holds stage 1's return address. The
 * stock loop cannot finish the copy any more, so the fallback copies it all here.
 * Removal clears the first branch's offset: it then goes straight to the copy. */
    .syntax unified
    .arm
    .section .entry, "ax", %progbits
    b fm_autostart_entry
    .word 0
    .global fm_stock_copy
fm_stock_copy:
    ldr r0, =FM_COPY_SOURCE
    ldr r1, =FM_COPY_DESTINATION
    ldr r2, =FM_COPY_SIZE
1:  ldmia r0!, {r3-r10}
    stmia r1!, {r3-r10}
    subs r2, r2, #32
    bne 1b
    bx lr
    .ltorg
