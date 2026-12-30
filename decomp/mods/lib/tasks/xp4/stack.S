#include "x70mod.h"
.syntax unified
.arm

/* X-Processor 4 kernels: the scheduler's dispatch (X-T3 5.11 0x40118..0x4013c) calls the stack check
 * (X-T3 0x58ba0, X-T4 2.12 0x589e0) for the thread it resumes. The check reads the thread block saved
 * stack pointer (+8) against the block's stack_start (+0xc) and stack_end (+0x10) and ends in svc #0xff
 * (X-T3 0x58d2c, X-T4 0x58b6c) when it lies outside. Thread blocks start at kernel_task_blocks (X-T3
 * 0x65764, X-T4 0x655a4), 0x150 bytes each, indexed by the CONTEXTIDR thread id minus one; the id is
 * also stored at +0xcc. The bounds are widened to the whole address space for the duration of the call
 * and restored after the stack pointer is back on the thread's own stack. */
#define TCB_STRIDE 0x150

.section .text.FM_Tasks_callOnStack,"ax"
.global FM_Tasks_callOnStack
.type FM_Tasks_callOnStack,%function
FM_Tasks_callOnStack:
    push {r4, r5, r6, r7, lr}
    mov r4, #0
    mrc p15, 0, r3, c13, c0, 1
    cmp r3, #0
    beq 1f
    ldr r6, =kernel_task_blocks
    mov r5, #TCB_STRIDE
    sub r7, r3, #1
    mla r4, r5, r7, r6
    ldr r5, [r4, #0xcc]
    cmp r5, r3
    movne r4, #0
    beq 2f
    b 1f
2:
    ldr r5, [r4, #0xc]
    ldr r6, [r4, #0x10]
    mov r3, #0
    str r3, [r4, #0xc]
    mvn r3, #0
    str r3, [r4, #0x10]
1:
    mov r7, sp
    bic r0, r0, #7
    mov sp, r0
    mov r0, r2
    blx r1
    mov sp, r7
    cmp r4, #0
    strne r5, [r4, #0xc]
    strne r6, [r4, #0x10]
    pop {r4, r5, r6, r7, pc}
.size FM_Tasks_callOnStack, .-FM_Tasks_callOnStack
    .ltorg
