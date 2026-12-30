#include "x70mod.h"
.syntax unified
.arm

.section .text.FM_Tasks_callOnStack,"ax"
.global FM_Tasks_callOnStack
.type FM_Tasks_callOnStack,%function
FM_Tasks_callOnStack:
    /* R4 is callee-saved, so it can hold the original task SP across the call. */
    push {r4, lr}
    mov r4, sp
    bic r0, r0, #7
    mov sp, r0
    mov r0, r2
    blx r1
    mov sp, r4
    pop {r4, pc}
.size FM_Tasks_callOnStack, .-FM_Tasks_callOnStack
