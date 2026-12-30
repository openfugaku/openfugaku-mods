/* Boot event dispatch. The firmware sites select the startup mechanism through
 * xpp_boot_startup.inc; screen-on tail-calls its native target and resumes through its own thunk. */
#include "x70mod.h"
#include "xpp_boot_sites.h"
.syntax unified
.arm
#include "xpp_boot_startup.inc"
/* A body whose sites are out of branch reach (XPP_BOOT_LONG) gets a long branch over each
 * site's BL and the word after it; the thunks then also run that word and resume after it. */
#if XPP_BOOT_LONG
fm_hook_long_branch XPP_BOOT_SCREEN_ON_SITE, xpp_boot_screen_on, XPP_BOOT_SCREEN_ON_WORD, XPP_BOOT_SCREEN_ON_NEXT
#else
fm_hook_insn XPP_BOOT_SCREEN_ON_SITE, xpp_boot_screen_on, XPP_BOOT_SCREEN_ON_WORD
#endif

.section .text.xpp_boot_screen_on, "ax", %progbits
.balign 4
    .type xpp_boot_screen_on, %function
xpp_boot_screen_on:
    push {r0-r3, r12, lr}
    ldr r0, =xpp_boot_screen_on_state
    ldr r1, [r0]
    cmp r1, #0
    bne 1f
    /* Deliver only in a UI mode, REC to SETUP_PLAY (3..6): a JIG, updater or other start runs
     * stock alone, and a later screen-on in a UI mode still delivers. */
    ldr r2, =ui_mode
    ldrb r2, [r2]
    sub r2, r2, #3
    cmp r2, #3
    bhi 1f
    mov r1, #1
    str r1, [r0]
    ldr r0, =__start_fm_ev_FM_BootScreenOn
    ldr r1, =__stop_fm_ev_FM_BootScreenOn
    bl xpp_boot_run
    /* Every path hands the original call to stock unchanged as a tail call the audit verifies
     * (target `stock_tailcalls`); the call returns to xpp_boot_screen_on_resume. */
1:  pop {r0-r3, r12, lr}
    ldr r12, =XPP_BOOT_SCREEN_ON_TARGET
    ldr lr, =xpp_boot_screen_on_resume
.global xpp_boot_screen_on_stock_tailcall
xpp_boot_screen_on_stock_tailcall:
    bx r12

/* After the stock call: replay the word a long branch displaced, deliver Background once after a
 * delivered ScreenOn, and resume. Without a pending delivery it only loads the state word. */
.global xpp_boot_screen_on_resume
xpp_boot_screen_on_resume:
#if XPP_BOOT_LONG
    .word XPP_BOOT_SCREEN_ON_NEXT
#endif
    ldr r12, =xpp_boot_screen_on_state
    ldr r12, [r12]
    cmp r12, #1
    bne 2f
    push {r0-r3, r12, lr}
    ldr r0, =xpp_boot_screen_on_state
    mov r1, #2
    str r1, [r0]
    ldr r0, =__start_fm_ev_FM_BootBackground
    ldr r1, =__stop_fm_ev_FM_BootBackground
    bl xpp_boot_run
    pop {r0-r3, r12, lr}
#if XPP_BOOT_LONG
2:  ldr pc, =(XPP_BOOT_SCREEN_ON_SITE + 8)
#else
2:  ldr pc, =XPP_BOOT_SCREEN_ON_CONTINUATION
#endif
    .ltorg

.section .text.xpp_boot_run, "ax", %progbits
.balign 4
.global xpp_boot_run
    .type xpp_boot_run, %function
xpp_boot_run:
    push {r4, lr}
    mov r4, sp
    ldr sp, =xpp_boot_stack_end
    bl FM_Event_dispatchState
    mov sp, r4
    pop {r4, pc}
    .ltorg

.section .bss.xpp_boot_stack, "aw", %nobits
.balign 8
xpp_boot_stack:
    .space 0x4000
xpp_boot_stack_end:

/* 0 before ScreenOn, 1 with Background pending, 2 after both. */
.section .bss.xpp_boot_screen_on_state, "aw", %nobits
.balign 4
xpp_boot_screen_on_state:
    .space 4
