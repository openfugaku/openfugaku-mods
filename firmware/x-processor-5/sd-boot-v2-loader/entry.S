/* Offset 0 of the loader: the packager branches here from the start of marble_init.bin. */
    .section .text.entry, "ax", %progbits
    .global sdb2_entry
sdb2_entry:
    /* The stock setup gets the registers as the boot ROM left them, except the veneer
     * scratch registers x16 and x17. */
    stp x0, x1, [sp, #-16]!
    mrs x0, mpidr_el1
    and x0, x0, #255
    cbnz x0, 9f
    mov x0, sp
    adrp x1, sdb2_stack_top
    add x1, x1, :lo12:sdb2_stack_top
    mov sp, x1
    sub sp, sp, #256
    stp x2, x3, [sp]
    stp x4, x5, [sp, #16]
    stp x6, x7, [sp, #32]
    stp x8, x9, [sp, #48]
    stp x10, x11, [sp, #64]
    stp x12, x13, [sp, #80]
    stp x14, x15, [sp, #96]
    stp x18, x19, [sp, #112]
    stp x20, x21, [sp, #128]
    stp x22, x23, [sp, #144]
    stp x24, x25, [sp, #160]
    stp x26, x27, [sp, #176]
    stp x28, x29, [sp, #192]
    stp x30, x0, [sp, #208]
    mrs x1, nzcv
    str x1, [sp, #224]
    bl sdb2_prelude                 /* returns the setup's address, or halts */
    mov x16, x0
    ldr x1, [sp, #224]
    msr nzcv, x1
    ldp x2, x3, [sp]
    ldp x4, x5, [sp, #16]
    ldp x6, x7, [sp, #32]
    ldp x8, x9, [sp, #48]
    ldp x10, x11, [sp, #64]
    ldp x12, x13, [sp, #80]
    ldp x14, x15, [sp, #96]
    ldp x18, x19, [sp, #112]
    ldp x20, x21, [sp, #128]
    ldp x22, x23, [sp, #144]
    ldp x24, x25, [sp, #160]
    ldp x26, x27, [sp, #176]
    ldp x28, x29, [sp, #192]
    ldp x30, x0, [sp, #208]
    mov sp, x0
    ldp x0, x1, [sp], #16
    br x16
9:  wfi
    b 9b
    .size sdb2_entry, .-sdb2_entry

    .section .text.sdb2_initialize, "ax", %progbits
    .global sdb2_initialize
    .type sdb2_initialize, %function
sdb2_initialize:
    stp x29, x30, [sp, #-32]!
    stp x19, x20, [sp, #16]
    bl sdb2_call_initializer        /* on the stock stack, as the bootstrap would */
    mov x20, x0
    mov x19, sp
    adrp x16, sdb2_stack_top
    add x16, x16, :lo12:sdb2_stack_top
    mov sp, x16
    bl sdb2_load
    mov sp, x19
    mov x0, x20
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
    .size sdb2_initialize, .-sdb2_initialize

/* The loader's own stack. A build for a small SRAM window gives SDB2_STACK_BYTES; the deepest
 * path is an exFAT open (FatFs keeps its name buffers on the stack, about 1.3 KiB) down to a
 * block read, 2.0 KiB in all. */
#ifndef SDB2_STACK_BYTES
#define SDB2_STACK_BYTES 8192
#endif
    .bss
    .balign 16
    .zero SDB2_STACK_BYTES
    .global sdb2_stack_top
sdb2_stack_top:
