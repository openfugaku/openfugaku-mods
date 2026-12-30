/* Boot event runner: each subscriber runs in link order on a guarded init
 * stack. Image hooks deliver Settings, ScreenOn and Background at their boot sites;
 * runtime INIT delivers all three. Runtime teardown uses a separate fini table.
 * X70's startup stack has only 2004 bytes above dispatch_methods; a 2012-byte
 * initializer overwrote its lock owner. The dedicated stack also protects the
 * root task's 1 KiB stack. Peak use and guard failures remain observable. */
#include "x70mod.h"
#ifndef X70MOD_FINIS_CAPACITY
#define X70MOD_FINIS_CAPACITY 32
#endif
#ifndef X70MOD_INIT_STACK_SIZE
/* 6 KiB: the X70 1.10 and X-E2S 1.11 release selections peak at 2,104 bytes
 * (debug) and 2,064 (release) through REC (x70mod_init_stack_peak, SD boot v2
 * release check, 2026-12-15), leaving 5 KiB above the guard. */
#define X70MOD_INIT_STACK_SIZE 0x1800
#endif
#define X70MOD_INIT_STACK_GUARD 0x400   /* bottom 1 KiB: never reached by a passing run */
#define X70MOD_INIT_STACK_PAINT 1414090313 /* 0x54494e49, "INIT": a fill pattern, not an address */
#define X70MOD_UNCACHED 0x40000000

.weak FM_Log_runInit
.syntax unified
.arm

#ifdef X70MOD_INIT_BOOT_HOOK
/* Early inits: the hooked bl at cpu_process_entry + 0x3c. Arguments, result
 * and return address of the stock callee are unchanged. */
    fm_hook_call cpu_process_entry, dispatch_initialize_interfaces, 1, x70mod_init_thunk

    .section .text.x70mod_init_thunk, "ax", %progbits
    .balign 4
    .global x70mod_init_thunk
    .type x70mod_init_thunk, %function
x70mod_init_thunk:
    push {r0-r3, r12, lr}
#ifdef X70MOD_INIT_CLEAR_SPILL_BSS
    bl x70mod_clear_spill_bss
#endif
    ldr r0, =__start_fm_ev_FM_BootSettings
    ldr r1, =__stop_fm_ev_FM_BootSettings
    mov r2, #0
    bl x70mod_run_boot_range
    pop {r0-r3, r12, lr}
    b dispatch_initialize_interfaces
    .ltorg
    .size x70mod_init_thunk, . - x70mod_init_thunk
    .global x70mod_init_early_call
    .type x70mod_init_early_call, %function
x70mod_init_early_call:
    push {r0-r3, r12, lr}
#ifdef X70MOD_INIT_CLEAR_SPILL_BSS
    bl x70mod_clear_spill_bss
#endif
    ldr r0, =__start_fm_ev_FM_BootSettings
    ldr r1, =__stop_fm_ev_FM_BootSettings
    mov r2, #0
    bl x70mod_run_boot_range
    pop {r0-r3, r12, pc}
    .ltorg
    .size x70mod_init_early_call, . - x70mod_init_early_call
#endif

#ifdef X70MOD_INIT_CLEAR_SPILL_BSS
/* The linker places overflow cache BSS and zero-filled shared sections in one
 * or more separately reserved RAM ranges. The SD image does not contain those
 * ranges, so clear them after the stock BSS setup and before any mod initializer
 * runs. Shared ranges are cleared through their uncached alias, the only way
 * they are accessed, so no cached line of them is left to write back. */
    .section .text.x70mod_clear_spill_bss, "ax", %progbits
    .balign 4
    .global x70mod_clear_spill_bss
    .type x70mod_clear_spill_bss, %function
x70mod_clear_spill_bss:
    push {r4-r11, lr}
    mov r2, #0
    mov r3, #0
    mov r4, #0
    mov r5, #0
    mov r6, #0
    mov r7, #0
    mov r8, #0
    mov r9, #0
    /* Keep the split-range symbols visible to mod consumers; the table is
     * otherwise their only initializer reference. */
    ldr r0, =__x70mod_spill_bss_start
    ldr r1, =__x70mod_spill_bss_end
    ldr r0, =__x70mod_spill_shared_start
    ldr r1, =__x70mod_spill_shared_end
    ldr r10, =__x70mod_spill_ranges_start
    ldr r11, =__x70mod_spill_ranges_end
.Lspill_range_loop:
    cmp r10, r11
    bhs .Lspill_ranges_done
    ldr r0, [r10], #4
    ldr r1, [r10], #4
    bl x70mod_clear_spill_range
    b .Lspill_range_loop
.Lspill_ranges_done:
    pop {r4-r11, pc}
/* Zero [r0, r1) with r2-r9 zero: 32-byte stores, then single bytes. */
x70mod_clear_spill_range:
1:  sub r12, r1, r0
    cmp r12, #32
    stmhs r0!, {r2-r9}
    bhs 1b
2:  cmp r0, r1
    strblo r2, [r0], #1
    blo 2b
    bx lr
    .ltorg
    .size x70mod_clear_spill_bss, . - x70mod_clear_spill_bss
#endif

#ifdef X70MOD_INIT_LATE_HOOK
    .weak x70mod_boot_background_first_frame
/* ScreenOn runs before the overlay loader; Background after it, once per boot. */
    fm_hook_call flashloader_task, load_overlay_sections, 1, x70mod_init_late_thunk, FM_PHASE_MAIN

    .section .text.x70mod_init_late_thunk, "ax", %progbits
    .balign 4
    .global x70mod_init_late_thunk
    .type x70mod_init_late_thunk, %function
x70mod_init_late_thunk:
    push {r0-r5, r12, lr}
    mov r4, #0
    ldr r1, =x70mod_boot_screen_on_done
    ldr r0, [r1]
    cmp r0, #0
    bne 1f
    mov r0, #1
    str r0, [r1]
    mov r4, #1
    ldr r1, =x70mod_inits_late_state
    str r4, [r1]
    ldr r0, =__start_fm_ev_FM_BootScreenOn
    ldr r1, =__stop_fm_ev_FM_BootScreenOn
    mov r2, #1
    bl x70mod_run_boot_range
    ldr r1, =x70mod_init_stack_overflows
    ldr r0, [r1]
    cmp r0, #0
    movne r4, #0
1:  ldmia sp, {r0-r3}
    bl load_overlay_sections
    mov r5, r0
    cmp r5, #0
    bne 2f
    /* The installer publishes overlay hooks only after a successful load. */
    .global x70mod_overlays_ready
x70mod_overlays_ready:
    mov r0, r0
    cmp r4, #0
    beq 2f
    /* lib/startup/exr2/first-frame, when the image links it. */
    ldr r0, =x70mod_boot_background_first_frame
    cmp r0, #0
    blxne r0
    ldr r0, =__start_fm_ev_FM_BootBackground
    ldr r1, =__stop_fm_ev_FM_BootBackground
    mov r2, #2
    bl x70mod_run_boot_range
    ldr r1, =x70mod_init_stack_overflows
    ldr r0, [r1]
    cmp r0, #0
    ldreq r1, =x70mod_inits_late_state
    moveq r0, #2
    streq r0, [r1]
2:  mov r0, r5
    add sp, sp, #4
    pop {r1-r5, r12, pc}
    .ltorg
    .size x70mod_init_late_thunk, . - x70mod_init_late_thunk

    .section .x70mod.shared.x70mod_inits_late_state, "aw", %progbits
    .balign 4
    .global x70mod_inits_late_state
    .type x70mod_inits_late_state, %object
x70mod_inits_late_state:
    .word 0
    .size x70mod_inits_late_state, 4

    .section .bss.x70mod_boot_screen_on_done, "aw", %nobits
    .balign 4
    /* Nonzero once FM_BootScreenOn has begun; lib/settings reads it. */
    .global x70mod_boot_screen_on_done
    .type x70mod_boot_screen_on_done, %object
x70mod_boot_screen_on_done:
    .space 4
    .size x70mod_boot_screen_on_done, 4
#endif

/* Runtime INIT delivers startup, main, then overlays. */
    .section .text.x70mod_run_inits, "ax", %progbits
    .balign 4
    .global x70mod_run_inits
    .type x70mod_run_inits, %function
x70mod_run_inits:
    push {r4-r6, lr}
    ldr r6, =x70mod_init_stack_overflows
    ldr r5, [r6]
    ldr r0, =__start_fm_ev_FM_BootSettings
    ldr r1, =__stop_fm_ev_FM_BootSettings
    mov r2, #0
    bl x70mod_run_boot_range
    mov r4, r0
    ldr r0, =__start_fm_ev_FM_BootScreenOn
    ldr r1, =__stop_fm_ev_FM_BootScreenOn
    ldr r2, [r6]
    cmp r2, r5
    beq 1f
    ldr r2, =x70mod_init_stack_refused
    ldr r3, [r2]
2:  cmp r0, r1
    addlo r0, r0, #16
    addlo r3, r3, #1
    blo 2b
    ldr r0, =__start_fm_ev_FM_BootBackground
    ldr r1, =__stop_fm_ev_FM_BootBackground
5:  cmp r0, r1
    addlo r0, r0, #16
    addlo r3, r3, #1
    blo 5b
    str r3, [r2]
    mov r0, r4
    pop {r4-r6, pc}
1:  ldr r0, =__start_fm_ev_FM_BootScreenOn
    ldr r1, =__stop_fm_ev_FM_BootScreenOn
    mov r2, #1
    bl x70mod_run_boot_range
    add r4, r4, r0
    ldr r0, =__start_fm_ev_FM_BootBackground
    ldr r1, =__stop_fm_ev_FM_BootBackground
    ldr r2, [r6]
    cmp r2, r5
    beq 3f
    ldr r2, =x70mod_init_stack_refused
    ldr r3, [r2]
4:  cmp r0, r1
    addlo r0, r0, #16
    addlo r3, r3, #1
    blo 4b
    str r3, [r2]
    mov r0, r4
    pop {r4-r6, pc}
3:  mov r2, #2
    bl x70mod_run_boot_range
    add r0, r4, r0
    pop {r4-r6, pc}
    .ltorg
    .size x70mod_run_inits, . - x70mod_run_inits

/* Deliver a range of FM_Subscriber records on the guarded init stack. r0/r1 bound the records, r2 is the logging phase (0/1/2).
 * Return the number called; an overflow refuses the rest of this event. */
    .section .text.x70mod_run_boot_range, "ax", %progbits
    .balign 4
    .global x70mod_run_boot_range
    .type x70mod_run_boot_range, %function
x70mod_run_boot_range:
    cmp r0, r1
    moveq r0, #0
    bxeq lr
    push {r3-r11, lr}
    mov r4, r0
    mov r5, r1
    mov r8, r2
    mov r6, #0
    mov r9, sp
    ldr r10, =x70mod_init_stack
    tst r9, #X70MOD_UNCACHED
    orrne r10, r10, #X70MOD_UNCACHED
    sub r0, r9, r10
    cmp r0, #X70MOD_INIT_STACK_SIZE
    movls r11, #0
    bls 1f
    mov r11, #1
    ldr r0, =X70MOD_INIT_STACK_PAINT
    mov r1, r0
    mov r2, r0
    mov r12, r0
    mov r3, r10
    add lr, r10, #X70MOD_INIT_STACK_SIZE
5:  stmia r3!, {r0, r1, r2, r12}
    cmp r3, lr
    blo 5b
    mov sp, lr
1:  cmp r4, r5
    bhs 2f
    ldr r3, [r4]                    /* handler and its call counter */
    ldr r0, [r4, #4]
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
    add r4, r4, #16
    add r6, r6, #1
    ldr r2, =FM_Log_runInit
    cmp r2, #0
    beq 4f
    mov r0, r3
    mov r1, r8
    blx r2
    b 6f
4:  blx r3
6:  cmp r11, #0
    beq 1b
    ldr r2, =X70MOD_INIT_STACK_PAINT
    mov r0, r10
    add r1, r10, #X70MOD_INIT_STACK_GUARD
7:  ldmia r0!, {r3, r12}
    cmp r3, r2
    cmpeq r12, r2
    bne 8f
    cmp r0, r1
    blo 7b
    b 1b
8:  ldr r0, =x70mod_init_stack_overflows
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
    ldr r1, [r4, #-16]
    ldr r0, =x70mod_init_stack_overflow_init
    str r1, [r0]
    ldr r0, =x70mod_init_stack_refused
    ldr r1, [r0]
12: cmp r4, r5
    addlo r4, r4, #16
    addlo r1, r1, #1
    blo 12b
    str r1, [r0]
2:  cmp r11, #0
    beq 9f
    ldr r2, =X70MOD_INIT_STACK_PAINT
    mov r0, r10
    add r1, r10, #X70MOD_INIT_STACK_SIZE
10: cmp r0, r1
    bhs 11f
    ldr r3, [r0]
    cmp r3, r2
    addeq r0, r0, #4
    beq 10b
11: sub r3, r1, r0
    ldr r0, =x70mod_init_stack_peak
    ldr r1, [r0]
    cmp r3, r1
    strhi r3, [r0]
    mov sp, r9
9:  mov r0, r6
    pop {r3-r11, pc}
    .ltorg
    .size x70mod_run_boot_range, . - x70mod_run_boot_range

/* The init stack: its own .bss section, kept out of the BSS spill region
 * (mod.INIT_STACK_SECTION), whose clearing is itself an early init. */
    .section .bss.x70mod_init_stack, "aw", %nobits
    .balign 32
    .global x70mod_init_stack
    .type x70mod_init_stack, %object
x70mod_init_stack:
    .space X70MOD_INIT_STACK_SIZE
    .size x70mod_init_stack, X70MOD_INIT_STACK_SIZE

/* Init stack records, readable by bug reports and tests (uncached alias):
 * peak bytes used by any run, guard overflows, the init that reached the
 * guard (latest) and the inits refused after it. */
    .section .x70mod.shared.x70mod_init_stack_state, "aw", %progbits
    .balign 4
    .global x70mod_init_stack_peak
    .type x70mod_init_stack_peak, %object
x70mod_init_stack_peak:
    .word 0
    .size x70mod_init_stack_peak, 4
    .global x70mod_init_stack_overflows
    .type x70mod_init_stack_overflows, %object
x70mod_init_stack_overflows:
    .word 0
    .size x70mod_init_stack_overflows, 4
    .global x70mod_init_stack_overflow_init
    .type x70mod_init_stack_overflow_init, %object
x70mod_init_stack_overflow_init:
    .word 0
    .size x70mod_init_stack_overflow_init, 4
    .global x70mod_init_stack_refused
    .type x70mod_init_stack_refused, %object
x70mod_init_stack_refused:
    .word 0
    .size x70mod_init_stack_refused, 4

#ifdef X70MOD_TEARDOWN
/* x70mod_run_finis: call every x70mod_finis[] entry, last first. Returns
 * r0 = entries called (0 when the count exceeds the capacity). */
    .section .text.x70mod_run_finis, "ax", %progbits
    .balign 4
    .global x70mod_run_finis
    .type x70mod_run_finis, %function
x70mod_run_finis:
    push {r4-r6, lr}
    ldr r4, =x70mod_finis
    ldr r5, =x70mod_finis_count
    ldr r5, [r5]
    cmp r5, #X70MOD_FINIS_CAPACITY
    movhi r0, #0
    pophi {r4-r6, pc}
    mov r6, r5
1:  subs r5, r5, #1
    bmi 2f
    ldr r3, [r4, r5, lsl #2]
    blx r3
    b 1b
2:  mov r0, r6
    pop {r4-r6, pc}
    .ltorg
    .size x70mod_run_finis, . - x70mod_run_finis

/* Fini table: capacity function pointers, then the count. */
    .section .rodata.x70mod_finis, "a", %progbits
    .balign 4
    .global x70mod_finis
    .type x70mod_finis, %object
x70mod_finis:
    .space 4 * X70MOD_FINIS_CAPACITY
    .size x70mod_finis, . - x70mod_finis
    .global x70mod_finis_count
    .type x70mod_finis_count, %object
x70mod_finis_count:
    .word 0
    .size x70mod_finis_count, 4
#endif

