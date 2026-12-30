/* runtime_armv7a.S: control stub linked first into an X-Processor Pro
 * (Cortex-A7) `--mode runtime` build. Same contract as lib/runtime.S:
 * decomp/mods/README.md, "Runtime mode".
 *
 *   x70mod_control (region + 0)   r0 = op; returns 0; mailbox in the state
 *     1 INSTALL   every word must hold `old` (else -116, nothing written);
 *                 clean+invalidate each line, store `new`, clean+invalidate
 *                 the line again, then ICIALLU, DSB, ISB
 *     2 ROLLBACK  every word must hold `new` or `old` (else -116); runs the
 *                 TEARDOWN work first if INIT ran (else -16 while busy),
 *                 then stores `old`, same cache sequence
 *     3 STATUS    counts only; writes nothing outside the state
 *     4 INIT      once per lease (inits_done, else -114; -114 too after
 *                 TEARDOWN): set inits_done, then deliver boot events in order through x70mod_run_inits (lib/init.S);
 *                 result = entries called
 *     5 TEARDOWN  drain asynchronous owners before setting finis_done;
 *                 the first time after INIT, call every
 *                 x70mod_finis[] entry, last first (x70mod_run_finis); then
 *                 x70_lifetime_teardown (lib/lifetime, when linked) stops
 *                 what the helpers registered, and frees the region's heap
 *                 blocks only once every hook word is stock; result =
 *                 resources still held
 *   x70mod_worker_cache           stock worker job, r0 = {mailbox, nonce},
 *     r1 = 8: clean+invalidate every word's line, ICIALLU, DSB, ISB, then
 *     mailbox = {nonce, MPIDR Aff0, status, lines}
 *
 * Differences from the Cortex-R4 stub, both facts of the X-Processor Pro:
 *  - core identity is MPIDR Aff0 (`mrc p15, 0, rX, c0, c0, 5`, masked to
 *    0xff; 0 on CPU0), not the CP14 CPUID the R4 exposes;
 *  - the lease state is linked and written at its own low cached address
 *    (read alias 0). 0x40000000-0x7fffffff is the X-T20's normal-uncached,
 *    read-only alias, so the R4 stub's alias stores cannot be used; stores
 *    go to the cached address and are made visible with DCCIMVAC/DSB and
 *    ICIALLU. The host Body supplies the both-core synchronization.
 *
 * Every entry checks the lease cookie (magic + LEASE_NONCE) in the state
 * and, for control, that it runs on CPU0. Callee-saved registers are
 * preserved. No stock routine is called by the stub itself.
 */
#ifndef LEASE_NONCE
#error "LEASE_NONCE must be defined by mod.py"
#endif
#ifndef X70MOD_WORDS_CAPACITY
#define X70MOD_WORDS_CAPACITY 128
#endif

.syntax unified
/* -mcpu=cortex-a7 from the pinned mod profile; every instruction here is ARMv7-A. */
.arm

.equ MAGIC, 0x4d303758              /* "X70M" */
.equ CPU0, 0                        /* MPIDR Aff0 */
.equ OP_INSTALL, 1
.equ OP_ROLLBACK, 2
.equ OP_STATUS, 3
.equ OP_INIT, 4
.equ OP_TEARDOWN, 5
.equ E_INVALID, -22
.equ E_BUSY, -16
.equ E_ALREADY, -114
.equ E_STALE, -116

/* state offsets (manifest runtime.state_layout) */
.equ S_MAGIC, 0
.equ S_NONCE, 4
.equ S_INSTALLED, 8
.equ S_CALLS, 12
.equ S_LAST_STATUS, 16
.equ S_LAST_OP, 20
.equ S_INITS_DONE, 24               /* 1 once INIT has started the inits */
.equ S_TOKEN, 28                    /* host-written per command */
.equ S_WORKER, 0x20                 /* CPU1 cache job mailbox (16 bytes) */
.equ S_FINIS_DONE, 0x30             /* 1 once TEARDOWN has run */
.equ S_LIVE, 0x34                   /* resources held after the last command */
.equ S_MAILBOX, 0x40                /* control mailbox (44 bytes) */
.equ S_SIZE, 0x80

    .weak x70_lifetime_quiesce
    .weak x70_lifetime_teardown
    .weak x70_lifetime_live
    .section .text.x70mod_runtime, "ax", %progbits
    .balign 4
    .global x70mod_control
    .type x70mod_control, %function
x70mod_control:
    push {r4-r8,lr}
    mov r5, r0                      /* op */
    ldr r4, =x70mod_state           /* low cached address (read alias 0) */
    mov r6, #0                      /* status */
    mov r7, #0                      /* result */
    mrc p15, 0, r8, c0, c0, 5      /* MPIDR */
    and r8, r8, #0xff               /* Aff0: the core within the cluster */
    cmp r8, #CPU0
    bne .Linvalid
    ldr r0, [r4, #S_MAGIC]
    ldr r1, =MAGIC
    cmp r0, r1
    bne .Linvalid
    ldr r0, [r4, #S_NONCE]
    ldr r1, =LEASE_NONCE
    cmp r0, r1
    bne .Linvalid
    ldr r0, =x70mod_words_count
    ldr r0, [r0]
    cmp r0, #X70MOD_WORDS_CAPACITY
    bhi .Linvalid
    cmp r5, #OP_INSTALL
    beq .Linstall
    cmp r5, #OP_ROLLBACK
    beq .Lrollback
    cmp r5, #OP_STATUS
    beq .Lstatus
    cmp r5, #OP_INIT
    beq .Linit
    cmp r5, #OP_TEARDOWN
    beq .Lteardown
    b .Linvalid

.Linstall:                          /* all words must be stock */
    bl .Lcount                      /* r0 = new, r1 = old, r2 = count */
    cmp r1, r2
    bne .Lstale
    mov r0, #2                      /* store `new` (entry offset 8) */
    bl .Lpublish
    mov r7, r0
    mov r0, #1
    str r0, [r4, #S_INSTALLED]
    b .Lfinish

.Lrollback:                         /* all words must be ours or stock */
    bl .Lcount
    add r0, r0, r1
    cmp r0, r2
    bne .Lstale
    ldr r0, [r4, #S_INITS_DONE]     /* drain before removing any hook */
    cmp r0, #0
    beq 1f
    bl .Lrun_teardown
    cmp r0, #0
    bne .Lbusy
1:  bl .Lcount
    add r0, r0, r1
    cmp r0, r2
    bne .Lstale
    mov r0, #1                      /* store `old` (entry offset 4) */
    bl .Lpublish
    mov r7, r0
    mov r0, #0
    str r0, [r4, #S_INSTALLED]
    b .Lfinish

.Lstatus:
    bl .Lcount
    mov r7, r2
    b .Lfinish

.Linit:                             /* once: flag first, then the table */
    ldr r0, [r4, #S_INITS_DONE]
    ldr r1, [r4, #S_FINIS_DONE]
    orr r0, r0, r1
    cmp r0, #0
    ldrne r6, =E_ALREADY
    bne .Lfinish
    mov r0, #1
    str r0, [r4, #S_INITS_DONE]
    dsb sy
    bl x70mod_run_inits
    mov r7, r0
    b .Lfinish

.Lteardown:
    bl .Lrun_teardown
    mov r7, r0
    b .Lfinish

/* r4 = state. Drain with services alive, then run finis once and stop the
 * lifetime registry. Returns r0 = owners or resources still held. */
.Lrun_teardown:
    push {r4, lr}
    ldr r0, [r4, #S_FINIS_DONE]
    cmp r0, #0
    bne 1f
    ldr r3, =x70_lifetime_quiesce
    cmp r3, #0
    moveq r0, #0
    blxne r3
    cmp r0, #0
    bne 2f
    mov r2, #1
    str r2, [r4, #S_FINIS_DONE]
    dsb sy
    ldr r1, [r4, #S_INITS_DONE]
    cmp r1, #0
    blne x70mod_run_finis
1:  bl .Lcount                      /* r0 = words holding new */
    cmp r0, #0
    moveq r0, #1                    /* every hook stock: memory may go too */
    movne r0, #0
    ldr r3, =x70_lifetime_teardown
    cmp r3, #0
    moveq r0, #0
    blxne r3
2:  pop {r4, pc}

.Lbusy:
    ldr r6, =E_BUSY
    b .Lfinish
.Lstale:
    ldr r6, =E_STALE
    b .Lfinish
.Linvalid:
    ldr r6, =E_INVALID
.Lfinish:                           /* counts after the operation */
    ldr r0, [r4, #S_MAGIC]          /* no count without a valid cookie */
    ldr r1, =MAGIC
    cmp r0, r1
    movne r0, #0
    movne r1, #0
    bne 1f
    ldr r0, =x70mod_words_count
    ldr r0, [r0]
    cmp r0, #X70MOD_WORDS_CAPACITY
    movhi r0, #0
    movhi r1, #0
    bhi 1f
    bl .Lcount
1:  add r2, r4, #S_MAILBOX
    ldr r3, =LEASE_NONCE
    str r3, [r2, #0]
    str r5, [r2, #4]
    str r6, [r2, #8]
    str r7, [r2, #12]
    str r0, [r2, #16]               /* words holding new */
    str r1, [r2, #20]               /* words holding old */
    str r8, [r2, #24]
    ldr r0, [r4, #S_INITS_DONE]
    str r0, [r2, #32]               /* inits_done */
    ldr r0, [r4, #S_FINIS_DONE]
    str r0, [r2, #36]               /* finis_done */
    push {r2, r3}
    ldr r3, =x70_lifetime_live
    cmp r3, #0
    moveq r0, #0
    blxne r3
    pop {r2, r3}
    str r0, [r2, #40]               /* live */
    str r0, [r4, #S_LIVE]
    str r6, [r4, #S_LAST_STATUS]
    str r5, [r4, #S_LAST_OP]
    ldr r0, [r4, #S_CALLS]
    add r0, r0, #1
    str r0, [r4, #S_CALLS]
    dsb sy
    ldr r0, [r4, #S_TOKEN]          /* completion token last */
    str r0, [r2, #28]
    dsb sy
    bl .Lclean_state                /* mailbox visible at its low address */
    mov r0, #0
    pop {r4-r8,pc}

/* Clean+invalidate every line of the lease state (S_SIZE bytes) with MVA. */
.Lclean_state:
    push {r0, r1}
    ldr r0, =x70mod_state
    mov r1, #S_SIZE
1:  mcr p15, 0, r0, c7, c14, 1      /* DCCIMVAC */
    add r0, r0, #32
    subs r1, r1, #32
    bne 1b
    dsb sy
    pop {r0, r1}
    bx lr

/* r0 = new count, r1 = old count, r2 = table count; uses r3, r12, lr. */
.Lcount:
    push {r4-r6,lr}
    ldr r3, =x70mod_words
    ldr r2, =x70mod_words_count
    ldr r2, [r2]
    mov r0, #0
    mov r1, #0
    mov r4, r2
1:  subs r4, r4, #1
    bmi 2f
    ldr r12, [r3]
    ldr r12, [r12]                  /* read alias 0: the cached word itself */
    ldr r5, [r3, #8]
    ldr r6, [r3, #4]
    cmp r12, r5
    addeq r0, r0, #1
    cmp r12, r6
    addeq r1, r1, #1
    add r3, r3, #12
    b 1b
2:  pop {r4-r6,pc}

/* r0 = word index of the value to store (1 old, 2 new); returns r0 = count.
 * Per word: DCCIMVAC (cached line), DSB, cached store, DSB, DCCIMVAC;
 * then DSB, ICIALLU, DSB, ISB. */
.Lpublish:
    push {r4-r6,lr}
    lsl r6, r0, #2
    ldr r3, =x70mod_words
    ldr r4, =x70mod_words_count
    ldr r4, [r4]
    mov r5, r4
1:  subs r5, r5, #1
    bmi 2f
    ldr r12, [r3]
    bic r1, r12, #0x1f
    mcr p15, 0, r1, c7, c14, 1      /* DCCIMVAC: write back any dirty line first */
    dsb sy
    ldr r2, [r3, r6]
    str r2, [r12]                   /* one aligned word store */
    dsb sy
    mcr p15, 0, r1, c7, c14, 1      /* DCCIMVAC: write it back and drop the line */
    add r3, r3, #12
    b 1b
2:  bl .Lsync_icache
    mov r0, r4
    pop {r4-r6,pc}

.Lsync_icache:
    dsb sy
    mov r0, #0
    mcr p15, 0, r0, c7, c5, 0       /* ICIALLU */
    dsb sy
    isb sy
    bx lr
    .ltorg
    .size x70mod_control, . - x70mod_control

    .balign 4
    .global x70mod_worker_cache
    .type x70mod_worker_cache, %function
x70mod_worker_cache:                /* stock worker job on CPU1 (or CPU0) */
    cmp r1, #8
    mvnne r0, #21
    bxne lr
    push {r4-r8,lr}
    ldm r0, {r7, r8}                /* mailbox, nonce */
    mov r6, #0                      /* lines */
    ldr r0, =x70mod_state
    ldr r1, [r0, #S_MAGIC]
    ldr r2, =MAGIC
    cmp r1, r2
    ldreq r1, [r0, #S_NONCE]
    ldreq r2, =LEASE_NONCE
    cmpeq r1, r2
    ldrne r5, =E_INVALID
    bne 3f
    ldr r3, =x70mod_words
    ldr r4, =x70mod_words_count
    ldr r4, [r4]
    cmp r4, #X70MOD_WORDS_CAPACITY
    ldrhi r5, =E_INVALID
    bhi 3f
1:  subs r4, r4, #1
    bmi 2f
    ldr r1, [r3]
    bic r1, r1, #0x1f
    mcr p15, 0, r1, c7, c14, 1      /* DCCIMVAC */
    add r6, r6, #1
    add r3, r3, #12
    b 1b
2:  bl .Lsync_icache
    mov r5, #0
3:  mrc p15, 0, r2, c0, c0, 5      /* MPIDR */
    and r2, r2, #0xff
    str r8, [r7, #0]
    str r2, [r7, #4]
    str r5, [r7, #8]
    str r6, [r7, #12]
    dsb sy
    mov r0, #0
    pop {r4-r8,pc}
    .ltorg
    .size x70mod_worker_cache, . - x70mod_worker_cache

/* Words table: {address, old, new} x capacity, then the count.
 * mod.py fills it after the final link (region bytes and mods.elf). */
    .section .rodata.x70mod_words, "a", %progbits
    .balign 4
    .global x70mod_words
    .type x70mod_words, %object
x70mod_words:
    .space 12 * X70MOD_WORDS_CAPACITY
    .size x70mod_words, . - x70mod_words
    .global x70mod_words_count
    .type x70mod_words_count, %object
x70mod_words_count:
    .word 0
    .size x70mod_words_count, 4

/* Lease state, first in .x70mod.shared: linked at its own low cached address. */
    .section .x70mod.shared.x70mod_runtime, "aw", %progbits
    .balign 32
    .global x70mod_state
    .type x70mod_state, %object
x70mod_state:
    .word MAGIC, LEASE_NONCE
    .space S_SIZE - 8
    .size x70mod_state, . - x70mod_state
