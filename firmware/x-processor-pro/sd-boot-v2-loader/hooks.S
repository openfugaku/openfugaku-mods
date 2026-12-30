@ Fixed hook vectors retain the segment loader's stock continuations.
@ Values are supplied from the checked firmware facts by the builder.
@ Progress lamp: orange at the kernel hand-off, green once unit 6 is loaded,
@ off at the first unit-7 map, red if a hook site differs.
.macro lamp level
.if $lamp
    ldr r0, =$lamp
    ldr r1, =((($lamp_green | $lamp_red) << 16) | (\level))
    str r1, [r0]
.endif
.endm
b hook_stage2
b hook_seg6
b hook_seg7

.if $shared
@ Shared body loader: hook sites, stock words and mapper are in fixed state.
@ The hook blob is position-independent and copied to the selected payload.
hook_stage2:
    push {r0-r12, lr}
    mrc p15, 0, r0, c0, c0, 5
    ands r0, r0, #3
    bne stage2_return
    ldr r4, =$state
    ldr r5, [r4, #8]
    ldr r6, [r5]
    ldr r7, [r4, #12]
    cmp r6, r7
    bne stage2_return
    ldr r5, [r4, #16]
    ldr r6, [r5]
    ldr r7, [r4, #20]
    cmp r6, r7
    bne stage2_return
    ldr r5, [r4, #28]
    ldr r6, [r5]
    ldr r7, [r4, #32]
    cmp r6, r7
    bne stage2_return
    mov r0, #0
    mov r1, #0
    mvn r2, #0
    mov r3, #0
    bl apply
    ldr r4, =$state
    ldr r5, [r4, #8]
    ldr r6, [r4, #4]
    add r6, r6, #4
    sub r7, r6, r5
    sub r7, r7, #8
    mov r7, r7, asr #2
    ldr r8, =0xffffff
    and r7, r7, r8
    ldr r8, =0xea000000
    orr r7, r7, r8
    str r7, [r5]
    mcr p15, 0, r5, c7, c14, 1
    ldr r5, [r4, #16]
    ldr r6, [r4, #4]
    add r6, r6, #8
    sub r7, r6, r5
    sub r7, r7, #8
    mov r7, r7, asr #2
    ldr r8, =0xffffff
    and r7, r7, r8
    ldr r8, =0xeb000000
    orr r7, r7, r8
    str r7, [r5]
    mcr p15, 0, r5, c7, c14, 1
    dsb sy
    mov r0, #0
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb sy
    isb sy
stage2_return:
    pop {r0-r12, lr}
    mov pc, r3

hook_seg6:
    push {r0-r12, lr}
    mov r0, #1
    mov r1, #0
    mvn r2, #0
    mov r3, #0
    bl apply
    ldr r4, =$state
    ldr r0, [r4, #28]
    ldr r1, [r0]
    ldr r2, [r4, #32]
    cmp r1, r2
    bne seg6_maintain
    mov r1, #0
    str r1, [r0]
    mcr p15, 0, r0, c7, c14, 1
seg6_maintain:
    bl clean_inv_resident
    mov r0, #0
    dsb sy
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb sy
    isb sy
seg6_pop:
    pop {r0-r12, lr}
    pop {r4-r8, r11, pc}

hook_seg7:
    push {r0-r12, lr}
    mov r4, r0
    mov r5, r1
    mrs r10, cpsr
    cpsid if
    bl clean_inv_resident
    ldr r0, =$result
    mov r1, #64
    bl clean_inv_va_range
    bl dcache_clean_inv_all
    mrc p15, 0, r9, c1, c0, 0
    bic r8, r9, #5
    mcr p15, 0, r8, c1, c0, 0
    dsb sy
    isb sy
    mov r0, r4
    mov r1, r5
    bl clean_inv_va_range
    mov r0, #2
    mov r1, r4
    mov r2, r5
    mov r3, #0
    bl apply
    mov r0, r4
    mov r1, r5
    bl clean_inv_va_range
    dsb sy
    mcr p15, 0, r9, c1, c0, 0
    isb sy
    bl clean_inv_resident
    mov r0, #0
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb sy
    isb sy
    msr cpsr_c, r10
    pop {r0-r12, lr}
    ldr r12, =$state
    ldr r12, [r12, #24]
    bx r12
.else
hook_stage2:
    push {r0-r12, lr}
    @ Both cores pass stage 2's kernel branch. Core 0 owns patch installation;
    @ core 1 can arrive before the complete early-unit set exists.
    mrc p15, 0, r0, c0, c0, 5
    ands r0, r0, #3
    bne stage2_return
    mov r0, #0
    mov r1, #0
    mvn r2, #0
    mov r3, #0
    bl apply
    ldr r0, =$hook6_site
    ldr r1, [r0]
    ldr r2, =$hook6_word
    cmp r1, r2
    bne hang
    ldr r1, =$hook6_branch
    str r1, [r0]
    mcr p15, 0, r0, c7, c14, 1
    ldr r0, =$hook7_site
    ldr r1, [r0]
    ldr r2, =$hook7_word
    cmp r1, r2
    bne hang
    ldr r1, =$hook7_branch
    str r1, [r0]
    mcr p15, 0, r0, c7, c14, 1
    lamp ($lamp_green|$lamp_red)
    dsb sy
    mov r0, #0
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb sy
    isb sy
stage2_return:
    pop {r0-r12, lr}
    mov pc, r3

hook_seg6:
    push {r0-r12, lr}
    mov r0, #1
    mov r1, #0
    mvn r2, #0
    mov r3, #0
    bl apply
    lamp $lamp_green
    ldr r0, =$flag
    mov r1, #0
    str r1, [r0]
    mcr p15, 0, r0, c7, c14, 1
    bl clean_inv_resident
    mov r0, #0
    dsb sy
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb sy
    isb sy
    pop {r0-r12, lr}
    pop {r4-r8, r11, pc}

hook_seg7:
    push {r0-r12, lr}
    mov r4, r0
    mov r5, r1
    mrs r10, cpsr
    cpsid if
    bl clean_inv_resident
    ldr r0, =$result
    mov r1, #64
    bl clean_inv_va_range
    bl dcache_clean_inv_all
    mrc p15, 0, r9, c1, c0, 0
    bic r8, r9, #5
    mcr p15, 0, r8, c1, c0, 0
    dsb sy
    isb sy
    mov r0, r4
    mov r1, r5
    bl clean_inv_va_range
    mov r0, #2
    mov r1, r4
    mov r2, r5
    mov r3, #0
    bl apply
    mov r0, r4
    mov r1, r5
    bl clean_inv_va_range
    dsb sy
    mcr p15, 0, r9, c1, c0, 0
    isb sy
    bl clean_inv_resident
    mov r0, #0
    mcr p15, 0, r0, c7, c1, 0
    mcr p15, 0, r0, c7, c1, 6
    dsb sy
    isb sy
    msr cpsr_c, r10
    lamp 0
    pop {r0-r12, lr}
    ldr r12, =$mapper
    bx r12
.endif

@ Leaf helper: clean+invalidate the writable prefix of fm_boot_patch_resident
@ ([resident_base, resident_base + blob_offset)) to PoC (Inner Shareable broadcast).
@ Preserves r4, r5, r9, r10, sp; uses zero stack memory.
clean_inv_resident:
    ldr r0, =$result
    ldr r0, [r0, #8]
    cmp r0, #0
    bxeq lr
    bic r0, r0, #0xff
    bic r0, r0, #0xf00
    ldr r2, [r0]
    ldr r3, =0x52424d46
    cmp r2, r3
    bxne lr
    ldr r1, [r0, #20]
    b clean_inv_va_range

@ Leaf helper: clean+invalidate [r0, r0 + r1) to PoC (Inner Shareable broadcast).
@ Preserves r4, r5, r9, r10, sp; uses zero stack memory.
clean_inv_va_range:
    cmp r1, #0
    bxeq lr
    sub r2, r1, #1
    add r1, r0, r2
    bic r0, r0, #63
    bic r1, r1, #63
1:
    mcr p15, 0, r0, c7, c14, 1
    cmp r0, r1
    addlo r0, r0, #64
    blo 1b
    dsb sy
    bx lr

@ Leaf helper: clean+invalidate entire D-cache hierarchy (L1 + unified L2) by Set/Way.
@ Preserves r4, r5, r9, r10, sp; uses zero stack memory and zero literal loads.
dcache_clean_inv_all:
    dsb sy
    mrc p15, 1, r0, c0, c0, 1
    ands r3, r0, #0x07000000
    mov r3, r3, lsr #23
    beq dcache_done
    mov r12, #0
dcache_level:
    add r2, r12, r12, lsr #1
    mov r1, r0, lsr r2
    and r1, r1, #7
    cmp r1, #2
    blt dcache_next_level
    mcr p15, 2, r12, c0, c0, 0
    isb sy
    mrc p15, 1, r1, c0, c0, 0
    and r2, r1, #7
    add r2, r2, #4
    movw r6, #0x3ff
    ands r6, r6, r1, lsr #3
    clz r7, r6
    movw r8, #0x7fff
    ands r8, r8, r1, lsr #13
dcache_set:
    mov r11, r6
dcache_way:
    orr r1, r12, r11, lsl r7
    orr r1, r1, r8, lsl r2
    mcr p15, 0, r1, c7, c14, 2
    subs r11, r11, #1
    bge dcache_way
    subs r8, r8, #1
    bge dcache_set
dcache_next_level:
    add r12, r12, #2
    cmp r3, r12
    bgt dcache_level
dcache_done:
    mov r12, #0
    mcr p15, 2, r12, c0, c0, 0
    dsb sy
    isb sy
    bx lr

apply:
    ldr r12, =$result
    ldr r12, [r12, #8]
    cmp r12, #0
    bxeq lr
    bx r12
hang:
    lamp $lamp_red
halt:
    wfi
    b halt
.ltorg
