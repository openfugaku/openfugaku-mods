/* FM_Tasks_callOnStack (stack.S) for AArch64 bodies: the stack top is
 * rounded down to the 16-byte alignment AAPCS64 requires of SP. */
.section .text.FM_Tasks_callOnStack,"ax"
.global FM_Tasks_callOnStack
.type FM_Tasks_callOnStack,%function
FM_Tasks_callOnStack:
    /* X19 is callee-saved, so it can hold the original task SP across the call. */
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    str x19, [sp, #16]
    mov x19, sp
    and x0, x0, #~15
    mov sp, x0
    mov x0, x2
    blr x1
    mov sp, x19
    ldr x19, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
.size FM_Tasks_callOnStack, .-FM_Tasks_callOnStack
