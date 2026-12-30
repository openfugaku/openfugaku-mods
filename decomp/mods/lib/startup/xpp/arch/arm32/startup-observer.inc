/* Startup observer: dispatch after native initialization, then replay the
 * compare with its original inputs. A long branch displaces both the
 * initialization call and the compare, so forward that call first. */
#if XPP_BOOT_LONG
fm_hook_long_branch XPP_BOOT_STARTUP_SITE, xpp_boot_startup, XPP_BOOT_STARTUP_WORD, XPP_BOOT_STARTUP_NEXT
#else
fm_hook_insn XPP_BOOT_STARTUP_SITE, xpp_boot_startup, XPP_BOOT_STARTUP_WORD
#endif

.section .text.xpp_boot_startup, "ax", %progbits
.balign 4
    .type xpp_boot_startup, %function
xpp_boot_startup:
#if XPP_BOOT_LONG
    ldr lr, =xpp_boot_startup_observe
    ldr pc, =XPP_BOOT_STARTUP_TARGET
xpp_boot_startup_observe:
#endif
    push {r0-r3, r12, lr}
    ldr r0, =__start_fm_ev_FM_BootSettings
    ldr r1, =__stop_fm_ev_FM_BootSettings
    bl xpp_boot_run
    pop {r0-r3, r12, lr}
#if XPP_BOOT_LONG
    .word XPP_BOOT_STARTUP_NEXT
    ldr pc, =(XPP_BOOT_STARTUP_SITE + 8)
#else
    .word XPP_BOOT_STARTUP_WORD
    ldr pc, =XPP_BOOT_STARTUP_CONTINUATION
#endif
    .ltorg
