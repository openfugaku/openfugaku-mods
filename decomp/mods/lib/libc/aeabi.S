/* Former __aeabi_idivmod fallback, retained as source reference only.
 * Not built: the decomp symbol table now exports the stock helper at
 * 0x00bd6318, including the fallthrough remainder path at 0x00bd6320. */
.syntax unified
.arm

    .section .text.__aeabi_idivmod, "ax", %progbits
    .balign 4
    .global __aeabi_idivmod
    .type __aeabi_idivmod, %function
__aeabi_idivmod:
    push {r4, r5, lr}
    mov r4, r0                      /* numerator */
    mov r5, r1                      /* denominator */
    bl __aeabi_idiv                 /* r0 = quotient */
    mls r1, r0, r5, r4              /* remainder = n - q * d */
    pop {r4, r5, pc}
    .size __aeabi_idivmod, . - __aeabi_idivmod
