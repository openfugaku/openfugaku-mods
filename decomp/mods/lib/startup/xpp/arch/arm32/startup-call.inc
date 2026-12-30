/* Startup call hook: dispatch subscribers, then forward the original call. */
#if XPP_BOOT_LONG
fm_hook_long_branch XPP_BOOT_STARTUP_SITE, xpp_boot_startup, XPP_BOOT_STARTUP_WORD, XPP_BOOT_STARTUP_NEXT
#else
fm_hook_insn XPP_BOOT_STARTUP_SITE, xpp_boot_startup, XPP_BOOT_STARTUP_WORD
#endif

.section .text.xpp_boot_startup, "ax", %progbits
.balign 4
    .type xpp_boot_startup, %function
xpp_boot_startup:
    push {r0-r3, r12, lr}
    ldr r0, =__start_fm_ev_FM_BootSettings
    ldr r1, =__stop_fm_ev_FM_BootSettings
    bl xpp_boot_run
    pop {r0-r3, r12, lr}
    ldr r12, =XPP_BOOT_STARTUP_TARGET
#if XPP_BOOT_LONG
    /* The long branch displaced the word after the BL: the call returns here to run it. */
    ldr lr, =xpp_boot_startup_resume
#else
    ldr lr, =XPP_BOOT_STARTUP_CONTINUATION
#endif
.global xpp_boot_startup_stock_tailcall
xpp_boot_startup_stock_tailcall:
    bx r12
#if XPP_BOOT_LONG
.global xpp_boot_startup_resume
xpp_boot_startup_resume:
    .word XPP_BOOT_STARTUP_NEXT
    ldr pc, =(XPP_BOOT_STARTUP_SITE + 8)
#endif
    .ltorg
