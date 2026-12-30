/* AArch64 runtime control, AAPCS64. State offsets and operation numbers match
 * runtime.S. The CMD ABI supplies a string in x0, so the host places the
 * requested operation in S_LAST_OP before invoking x70mod_control.
 * TEARDOWN (5) and ROLLBACK drain lib/lifetime's owners, then stop what it
 * holds; neither waits, so the host repeats a busy call. ROLLBACK runs it even
 * without INIT (a hook may have started a timer) and keeps every hook while
 * anything is held. There are no X70_FINI records on this architecture.
 * Word entries are {u64 address, u32 old, u32 new}; init pointers are u64.
 * Code publication cleans data and broadcasts IC IALLUIS to the inner-shareable
 * domain. Body facts must qualify the executing cores' shareability domain. */
#ifndef LEASE_NONCE
#error "LEASE_NONCE must be defined by mod.py"
#endif
#ifndef X70MOD_INIT_MASK_IRQ
#define X70MOD_INIT_MASK_IRQ 0
#endif
#ifndef X70MOD_WORDS_CAPACITY
#define X70MOD_WORDS_CAPACITY 128
#endif
#ifndef RUNTIME_CORE_ID
#define RUNTIME_CORE_ID 0
#endif
.equ MAGIC, 0x4d303758
.equ S_MAGIC, 0
.equ S_NONCE, 4
.equ S_INSTALLED, 8
.equ S_CALLS, 12
.equ S_LAST_STATUS, 16
.equ S_LAST_OP, 20
.equ S_INITS_DONE, 24
.equ S_TOKEN, 28
.equ S_WORKER, 0x20
.equ S_FINIS_DONE, 0x30             /* 1 once TEARDOWN has drained */
.equ S_LIVE, 0x34                   /* resources held after the last command */
.equ S_MAILBOX, 0x40
.equ S_SIZE, 0x80

/* Optional drain for a library that publishes runtime-owned stock state. */
.weak x70mod_rollback_ready
.weak x70_lifetime_quiesce
.weak x70_lifetime_teardown
.weak x70_lifetime_live

.section .text.x70mod_runtime,"ax",%progbits
.balign 4
.global x70mod_control
.type x70mod_control,%function
x70mod_control:
    stp x19, x20, [sp, #-48]!
    stp x21, x22, [sp, #16]
    stp x23, x30, [sp, #32]
    adrp x19, x70mod_state
    add x19, x19, :lo12:x70mod_state
    ldr w20, [x19, #S_LAST_OP]
    mov w21, #0
    mov w22, #0
    mrs x23, mpidr_el1
    and w23, w23, #0xffffff
    cmp w23, #RUNTIME_CORE_ID
    b.ne .Linvalid
    ldr w9, [x19, #S_MAGIC]
    ldr w10, =MAGIC
    cmp w9, w10
    b.ne .Linvalid
    ldr w9, [x19, #S_NONCE]
    ldr w10, =LEASE_NONCE
    cmp w9, w10
    b.ne .Linvalid
    adrp x9, x70mod_words_count
    ldr w9, [x9, :lo12:x70mod_words_count]
    cmp w9, #X70MOD_WORDS_CAPACITY
    b.hi .Linvalid
    cmp w20, #1
    b.eq .Linstall
    cmp w20, #2
    b.eq .Lrollback
    cmp w20, #3
    b.eq .Lstatus
    cmp w20, #4
    b.eq .Linit
    cmp w20, #5
    b.eq .Lteardown
    b .Linvalid
.Linstall:
    bl .Lcount
    cmp w1, w2
    b.ne .Lstale
    mov w0, #12
    bl .Lpublish
    mov w22, w0
    mov w9, #1
    str w9, [x19, #S_INSTALLED]
    b .Lfinish
.Lrollback:
    bl .Lcount
    add w9, w0, w1
    cmp w9, w2
    b.ne .Lstale
    cbz w0, 1f
    ldr x9, =x70mod_rollback_ready
    cbz x9, 1f
    blr x9
    cbz w0, .Lbusy
1:
    bl .Lrun_teardown
    cbnz w0, .Lbusy
    mov w0, #8
    bl .Lpublish
    mov w22, w0
    str wzr, [x19, #S_INSTALLED]
    b .Lfinish
.Lstatus:
    bl .Lcount
    mov w22, w2
    b .Lfinish
.Linit:
    ldr w9, [x19, #S_INITS_DONE]
    ldr w10, [x19, #S_FINIS_DONE]
    orr w9, w9, w10
    cbnz w9, .Lalready
    mov w9, #1
    str w9, [x19, #S_INITS_DONE]
    dsb sy
    bl x70mod_run_inits
    mov w22, w0
    b .Lfinish
.Lteardown:
    bl .Lrun_teardown
    mov w22, w0
    b .Lfinish
.Lalready:
    mov w21, #-114
    b .Lfinish
.Lbusy:
    mov w21, #-16
    b .Lfinish
.Lstale:
    mov w21, #-116
    b .Lfinish
.Linvalid:
    mov w21, #-22
.Lfinish:
    ldr w9, [x19, #S_MAGIC]
    ldr w10, =MAGIC
    cmp w9, w10
    b.ne .Lno_count
    adrp x9, x70mod_words_count
    ldr w9, [x9, :lo12:x70mod_words_count]
    cmp w9, #X70MOD_WORDS_CAPACITY
    b.hi .Lno_count
    bl .Lcount
    b .Lmailbox
.Lno_count:
    mov w0, #0
    mov w1, #0
.Lmailbox:
    add x9, x19, #S_MAILBOX
    ldr w10, =LEASE_NONCE
    stp w10, w20, [x9]
    stp w21, w22, [x9, #8]
    stp w0, w1, [x9, #16]
    str w23, [x9, #24]
    ldr w10, [x19, #S_INITS_DONE]
    str w10, [x9, #32]
    ldr w10, [x19, #S_FINIS_DONE]
    str w10, [x9, #36]
    mov w0, #0
    ldr x9, =x70_lifetime_live
    cbz x9, 1f
    blr x9
1:  add x9, x19, #S_MAILBOX
    str w0, [x9, #40]
    str w0, [x19, #S_LIVE]
    stp w21, w20, [x19, #S_LAST_STATUS]
    ldr w10, [x19, #S_CALLS]
    add w10, w10, #1
    str w10, [x19, #S_CALLS]
    dsb sy
    ldr w10, [x19, #S_TOKEN]
    str w10, [x9, #28]
    mov x0, x19
    mov x1, #S_SIZE
    bl .Lclean_range
    mov w0, #0
    ldp x23, x30, [sp, #32]
    ldp x21, x22, [sp, #16]
    ldp x19, x20, [sp], #48
    ret

/* w0 = owners or resources still held; x19 = state. While a drain is pending
 * nothing is stopped. Heap blocks are freed, and counted, only once every hook
 * word is stock. */
.Lrun_teardown:
    stp x29, x30, [sp, #-16]!
    ldr w9, [x19, #S_FINIS_DONE]
    cbnz w9, 2f
    ldr x9, =x70_lifetime_quiesce
    cbz x9, 1f
    blr x9
    cbnz w0, 4f
1:  mov w9, #1
    str w9, [x19, #S_FINIS_DONE]
    dsb sy
2:  bl .Lcount
    cmp w0, #0
    cset w0, eq
    ldr x9, =x70_lifetime_teardown
    cbz x9, 3f
    blr x9
    b 4f
3:  mov w0, #0
4:  ldp x29, x30, [sp], #16
    ret

/* w0=new, w1=old, w2=count. Only caller-saved registers are used. */
.Lcount:
    adrp x9, x70mod_words
    add x9, x9, :lo12:x70mod_words
    adrp x10, x70mod_words_count
    ldr w2, [x10, :lo12:x70mod_words_count]
    mov w14, w2
    mov w0, #0
    mov w1, #0
1:  cbz w14, 2f
    ldr x10, [x9]
    ldr w11, [x10]
    ldp w12, w13, [x9, #8]
    cmp w11, w13
    cinc w0, w0, eq
    cmp w11, w12
    cinc w1, w1, eq
    add x9, x9, #16
    sub w14, w14, #1
    b 1b
2:  ret

/* x0 selects old/new byte offset. Guarding has completed before any store. */
.Lpublish:
    mov x14, x0
    adrp x9, x70mod_words
    add x9, x9, :lo12:x70mod_words
    adrp x10, x70mod_words_count
    ldr w15, [x10, :lo12:x70mod_words_count]
    mov w2, w15
1:  cbz w2, 2f
    ldr x10, [x9]
    dc civac, x10
    dsb sy
    ldr w11, [x9, x14]
    str w11, [x10]
    dsb sy
    dc civac, x10
    add x9, x9, #16
    sub w2, w2, #1
    b 1b
2:  dsb sy
    ic ialluis
    dsb ish
    isb
    mov w0, w15
    ret

/* x0=start, x1=length. CTR-derived line size; covers unaligned endpoints. */
.Lclean_range:
    add x1, x0, x1
    mrs x10, ctr_el0
    ubfx x10, x10, #16, #4
    mov x11, #4
    lsl x10, x11, x10
    sub x11, x10, #1
    bic x9, x0, x11
1:  cmp x9, x1
    b.hs 2f
    dc cvac, x9
    add x9, x9, x10
    b 1b
2:  dsb ish
    ret
.ltorg
.size x70mod_control, .-x70mod_control

.balign 4
.global x70mod_worker_cache
.type x70mod_worker_cache,%function
x70mod_worker_cache:
    cmp x1, #16
    b.eq 1f
    mov w0, #-22
    ret
1:  stp x19, x20, [sp, #-48]!
    stp x21, x22, [sp, #16]
    stp x23, x30, [sp, #32]
    ldr x19, [x0]
    ldr w20, [x0, #8]
    mov w21, #0
    mov w22, #-22
    adrp x9, x70mod_state
    add x9, x9, :lo12:x70mod_state
    ldr w10, [x9, #S_MAGIC]
    ldr w11, =MAGIC
    cmp w10, w11
    b.ne .Lworker_done
    ldr w10, [x9, #S_NONCE]
    ldr w11, =LEASE_NONCE
    cmp w10, w11
    b.ne .Lworker_done
    cmp w20, w11
    b.ne .Lworker_done
    adrp x9, x70mod_words_count
    ldr w21, [x9, :lo12:x70mod_words_count]
    cmp w21, #X70MOD_WORDS_CAPACITY
    b.hi .Lworker_bad_count
    adrp x9, x70mod_words
    add x9, x9, :lo12:x70mod_words
    mov w12, w21
1:  cbz w12, 2f
    ldr x10, [x9]
    dc civac, x10
    add x9, x9, #16
    sub w12, w12, #1
    b 1b
2:  dsb sy
    ic ialluis
    dsb ish
    isb
    mov w22, #0
    b .Lworker_done
.Lworker_bad_count:
    mov w21, #0
.Lworker_done:
    mrs x23, mpidr_el1
    and w23, w23, #0xffffff
    stp w20, w23, [x19]
    stp w22, w21, [x19, #8]
    mov x0, x19
    mov x1, #16
    bl .Lclean_range
    mov w0, #0
    ldp x23, x30, [sp, #32]
    ldp x21, x22, [sp, #16]
    ldp x19, x20, [sp], #48
    ret
.size x70mod_worker_cache, .-x70mod_worker_cache

.global x70mod_run_inits
.type x70mod_run_inits,%function
x70mod_run_inits:
    stp x19, x20, [sp, #-48]!
    stp x21, x30, [sp, #16]
    stp x22, x23, [sp, #32]
    adrp x9, __start_fm_ev_FM_BootSettings
    add x9, x9, :lo12:__start_fm_ev_FM_BootSettings
    adrp x10, __stop_fm_ev_FM_BootSettings
    add x10, x10, :lo12:__stop_fm_ev_FM_BootSettings
    cmp x9, x10
    b.ne .Lboot_has_subscribers
    adrp x9, __start_fm_ev_FM_BootScreenOn
    add x9, x9, :lo12:__start_fm_ev_FM_BootScreenOn
    adrp x10, __stop_fm_ev_FM_BootScreenOn
    add x10, x10, :lo12:__stop_fm_ev_FM_BootScreenOn
    cmp x9, x10
    b.ne .Lboot_has_subscribers
    adrp x9, __start_fm_ev_FM_BootBackground
    add x9, x9, :lo12:__start_fm_ev_FM_BootBackground
    adrp x10, __stop_fm_ev_FM_BootBackground
    add x10, x10, :lo12:__stop_fm_ev_FM_BootBackground
    cmp x9, x10
    b.ne .Lboot_has_subscribers
    mov w0, #0
    b .Lboot_restore
.Lboot_has_subscribers:
#ifndef X70MOD_INIT_CALLER_STACK
    /* XP5 ThreadX checks a resumed thread's saved SP against that thread's stack bounds
       (X-S20 3.30 0x5b640) and stops at svc 0xff when it is outside them. BootSettings runs on
       the private init stack with IRQ and FIQ masked, so its subscribers must not call the
       kernel: a service that readies or creates a higher-priority thread switches even with
       interrupts masked. BootScreenOn and BootBackground run on the caller's thread and stack,
       because they start work (x70_settings_boot_done creates the timer thread). */
    mov x23, sp
#if X70MOD_INIT_MASK_IRQ
    mrs x22, daif
    msr daifset, #3
#endif
    adrp x9, x70mod_init_stack_end
    add x9, x9, :lo12:x70mod_init_stack_end
    mov sp, x9
#endif
    mov w21, #0
    adrp x19, __start_fm_ev_FM_BootSettings
    add x19, x19, :lo12:__start_fm_ev_FM_BootSettings
    adrp x20, __stop_fm_ev_FM_BootSettings
    add x20, x20, :lo12:__stop_fm_ev_FM_BootSettings
    bl .Lrun_boot_subscribers
#ifndef X70MOD_INIT_CALLER_STACK
    mov sp, x23
#if X70MOD_INIT_MASK_IRQ
    msr daif, x22
#endif
#endif
    adrp x19, __start_fm_ev_FM_BootScreenOn
    add x19, x19, :lo12:__start_fm_ev_FM_BootScreenOn
    adrp x20, __stop_fm_ev_FM_BootScreenOn
    add x20, x20, :lo12:__stop_fm_ev_FM_BootScreenOn
    bl .Lrun_boot_subscribers
    adrp x19, __start_fm_ev_FM_BootBackground
    add x19, x19, :lo12:__start_fm_ev_FM_BootBackground
    adrp x20, __stop_fm_ev_FM_BootBackground
    add x20, x20, :lo12:__stop_fm_ev_FM_BootBackground
    bl .Lrun_boot_subscribers
    mov w0, w21
.Lboot_restore:
    ldp x22, x23, [sp, #32]
    ldp x21, x30, [sp, #16]
    ldp x19, x20, [sp], #48
    ret
.size x70mod_run_inits, .-x70mod_run_inits

/* FM_Subscriber is three LP64 pointers and a padded phase word. x19/x20 delimit the event and x21
 * accumulates the number called; handlers preserve those registers. */
.Lrun_boot_subscribers:
    stp x29, x30, [sp, #-16]!
1:  cmp x19, x20
    b.hs 2f
    ldp x16, x9, [x19]
    ldr w10, [x9]
    add w10, w10, #1
    str w10, [x9]
    add x19, x19, #32
    blr x16
    add w21, w21, #1
    b 1b
2:  ldp x29, x30, [sp], #16
    ret

.section .rodata.x70mod_words,"a",%progbits
.balign 8
.global x70mod_words
.type x70mod_words,%object
x70mod_words:
.space 16 * X70MOD_WORDS_CAPACITY
.size x70mod_words, .-x70mod_words
.global x70mod_words_count
.type x70mod_words_count,%object
x70mod_words_count:
.word 0
.size x70mod_words_count,4
.section .x70mod.shared.x70mod_runtime,"aw",%progbits
.balign 64
.global x70mod_state
.type x70mod_state,%object
x70mod_state:
.word MAGIC, LEASE_NONCE
.space S_SIZE-8
.size x70mod_state, .-x70mod_state
