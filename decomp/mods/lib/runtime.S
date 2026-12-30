/* runtime.S: control stub linked first into every `mod.py --mode runtime`
 * build (decomp/mods/README.md, "Runtime mode"). Cortex-R4 A32.
 *
 * The runtime placer (tools/x70_mod_install.py) writes the region into a
 * block it allocated with stock malloc, then points the stock USB query
 * callback at the region base. The stock caller runs it on CPU0 with the
 * query tag (the operation) in r0, and patches the words
 * table that mod.py fills after the final link.
 *
 *   x70mod_control (region + 0)   r0 = op; returns 0; mailbox in the state
 *     1 INSTALL   every word must hold `old` (else -116, nothing written);
 *                 clean+invalidate each line, store `new` through the
 *                 uncached alias, clean+invalidate the line again, then
 *                 ICIALLU, DSB, ISB
 *     2 ROLLBACK  every word must hold `new` or `old` (else -116); runs the
 *                 TEARDOWN work first if INIT ran and TEARDOWN has not, then
 *                 stores `old`, same cache sequence
 *     3 STATUS    counts only; writes nothing outside the state
 *     4 INIT      once per lease (inits_done, else -114; -114 too after
 *                 TEARDOWN): set inits_done, then deliver boot events in order through x70mod_run_inits (lib/init.S);
 *                 result = entries called
 *     5 TEARDOWN  set finis_done; the first time after INIT, call every
 *                 x70mod_finis[] entry, last first (x70mod_run_finis); then
 *                 x70_lifetime_teardown (lib/lifetime, when linked) stops
 *                 what the helpers registered, and frees the region's heap
 *                 blocks only once every hook word is stock; result =
 *                 resources still held, counting heap blocks only then
 *                 (0 before ROLLBACK: nothing but memory remains; 0 after
 *                 it: nothing can enter the region). Repeatable
 *   x70mod_worker_cache           stock worker job, r0 = {mailbox, nonce},
 *     r1 = 8: clean+invalidate every word's line, ICIALLU, DSB, ISB, then
 *     mailbox = {nonce, CP14 CPU id, status, lines}
 *
 * Every entry checks the lease cookie (magic + LEASE_NONCE) in the state
 * and, for control, that it runs on CPU0 (CP14 id 0x4003). Callee-saved
 * registers are preserved; stack use is one push of six registers, as in
 * patch_control, plus, for INIT, TEARDOWN and ROLLBACK, the runners and the
 * mods' init and fini functions. Every mailbox reports finis_done and the
 * live count (x70_lifetime_live, 0 without lib/lifetime). No stock routine is
 * called by the stub itself.
 */
#ifndef LEASE_NONCE
#error "LEASE_NONCE must be defined by mod.py"
#endif
#ifndef X70MOD_WORDS_CAPACITY
#define X70MOD_WORDS_CAPACITY 128
#endif

.syntax unified
/* -march=armv7-a from mod.py flags; every instruction here is also ARMv7-R */
.arm

.equ MAGIC, 0x4d303758              /* "X70M" */
.equ UNCACHED, 0x40000000
.equ CPU0_ID, 0x4003
.equ OP_INSTALL, 1
.equ OP_ROLLBACK, 2
.equ OP_STATUS, 3
.equ OP_INIT, 4
.equ OP_TEARDOWN, 5
.equ E_INVALID, -22
.equ E_ALREADY, -114
.equ E_STALE, -116
.equ E_BUSY, -16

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

    .weak x70_lifetime_teardown
    .weak x70_lifetime_quiesce
    .weak x70_lifetime_live
    .section .text.x70mod_runtime, "ax", %progbits
    .balign 4
    .global x70mod_control
    .type x70mod_control, %function
x70mod_control:
    push {r4-r8,lr}
    mov r5, r0                      /* op */
    ldr r4, =x70mod_state           /* uncached alias */
    mov r6, #0                      /* status */
    mov r7, #0                      /* result */
    mrc p14, 0, r8, c2, c0, 0       /* CPU identity */
    ldr r0, =CPU0_ID
    cmp r8, r0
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
1:
    bl .Lcount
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
    ldr r1, [r4, #S_INITS_DONE]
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
    mov r0, #0
    pop {r4-r8,pc}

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
    orr r12, r12, #UNCACHED
    ldr r12, [r12]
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
 * Per word: DCCIMVAC (cached line), DSB, uncached store, DSB, DCCIMVAC;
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
    orr r12, r12, #UNCACHED
    str r2, [r12]                   /* one aligned word store */
    dsb sy
    mcr p15, 0, r1, c7, c14, 1      /* DCCIMVAC: drop the stale cached line */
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
3:  mrc p14, 0, r2, c2, c0, 0
    str r8, [r7, #0]
    str r2, [r7, #4]
    str r5, [r7, #8]
    str r6, [r7, #12]
    dsb sy
    mov r0, #0
    pop {r4-r8,pc}
    .ltorg
    .size x70mod_worker_cache, . - x70mod_worker_cache

/* Words table: {address (cached), old, new} x capacity, then the count.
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

/* Lease state, linked at the uncached alias (.x70mod.shared). */
    .section .x70mod.shared.x70mod_runtime, "aw", %progbits
    .balign 32
    .global x70mod_state
    .type x70mod_state, %object
x70mod_state:
    .word MAGIC, LEASE_NONCE
    .space S_SIZE - 8
    .size x70mod_state, . - x70mod_state
