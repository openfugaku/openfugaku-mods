@ X-Processor 4 flash preload: place the linked mod regions before the stock
@ loader loads the application.
@
@ The update packager (tools/firmware_update_xp4.py, format
@ "xp4-type6-preload") stores this routine in the grown flash copy of a raw
@ unit the stock loader copies to RAM, and points the loader's call of its
@ application load routine here. The loader has copied every raw unit and
@ finished their BSS clears by then. The routine
@
@   1. zeroes each listed RAM range with word stores (the storage an SD card
@      image carries as zeros or FFINIT zeroes, and the RAM the grown copy
@      filled with stored mod bytes), and cleans and invalidates its data
@      cache lines: a zero written back later would overwrite what the
@      reader's DMA transfer puts there;
@   2. reads each stored piece from mapped serial flash to its RAM address
@      with the stock loader's flash reader, the call the loader makes for a
@      raw unit, and cleans and invalidates its data cache lines;
@   3. invalidates the instruction cache and branch predictor;
@   4. continues at the stock application load routine, which returns its own
@      status to the loader. A failed read returns the reader's nonzero
@      status instead, which the loader treats as a failed load.
@
@ Position independent. The packager appends the configuration words:
@
@   reader, continuation,
@   zero range count, {start, end} ...,
@   piece count, {RAM address, mapped flash address, bytes} ...
@
@ Every address and length is a multiple of four.
        .syntax unified
        .arch   armv7-a
        .arm
        .text
        .global xp4_preload
        .type   xp4_preload, %function
xp4_preload:
        push    {r4, r5, r6, r7, r8, lr}
        adr     r4, xp4_preload_config
        ldmia   r4!, {r6, r7}           @ stock flash reader, stock application load
        ldr     r5, [r4], #4            @ zero ranges
        mov     r2, #0
.Lzero_next:
        subs    r5, r5, #1
        blo     .Lzeroed
        ldmia   r4!, {r0, r1}           @ start, end
        bic     r3, r0, #31
.Lzero_word:
        cmp     r0, r1
        strlo   r2, [r0], #4
        blo     .Lzero_word
.Lzero_line:
        mcr     p15, 0, r3, c7, c14, 1  @ DCCIMVAC
        add     r3, r3, #32
        cmp     r3, r1
        blo     .Lzero_line
        b       .Lzero_next
.Lzeroed:
        dsb     sy
        ldr     r5, [r4], #4
.Lpiece_next:
        subs    r5, r5, #1
        blo     .Ldone
        ldmia   r4!, {r0, r1, r2}       @ RAM address, mapped flash address, bytes
        mov     r3, #0                  @ no progress callback
        blx     r6
        cmp     r0, #0
        popne   {r4, r5, r6, r7, r8, pc}
        ldr     r0, [r4, #-12]
        ldr     r1, [r4, #-4]
        add     r1, r0, r1
.Lclean_line:
        mcr     p15, 0, r0, c7, c14, 1  @ DCCIMVAC
        add     r0, r0, #32
        cmp     r0, r1
        blo     .Lclean_line
        b       .Lpiece_next
.Ldone:
        mov     r0, #0
        mcr     p15, 0, r0, c7, c5, 0   @ ICIALLU
        mcr     p15, 0, r0, c7, c5, 6   @ BPIALL
        dsb     sy
        isb
        mov     r12, r7
        pop     {r4, r5, r6, r7, r8, lr}
        bx      r12
        .size   xp4_preload, . - xp4_preload
        .balign 4
xp4_preload_config:
