.syntax unified
.arm
.text

.global record_stack
.type record_stack,%function
record_stack:
    bx lr
.size record_stack, .-record_stack

/* The outer callback receives the inner stack top as its argument. */
.global call_on_inner_stack
.type call_on_inner_stack,%function
call_on_inner_stack:
    push {r4, lr}
    ldr r1, =record_stack
    mov r2, #0
    bl FM_Tasks_callOnStack
.global resume_outer_stack
resume_outer_stack:
    pop {r4, pc}
.size call_on_inner_stack, .-call_on_inner_stack
.ltorg
