/* X-Processor 5 image-mode startup hooks and Settings init-stack runner.
 *
 * Settings runs on core 0 at the startup sequence's call to the saved-settings
 * load phase, before stock restores settings. ScreenOn runs on core 1 before
 * flashloader_action0 loads section 5; late hooks (main-phase words) and
 * Background run after flashloader_action0 returns and before section7_init.
 *
 * All three points run on stock threads (initcont, then flashloader_task), and
 * XP5 ThreadX stops at svc 0xff when it switches a thread whose SP is outside
 * that thread's stack (X-S20 3.30 0x5b640). Settings runs on x70mod_init_stack
 * with IRQ and FIQ masked, so its subscribers must not call the kernel: a
 * service that readies or creates a higher-priority thread switches even with
 * interrupts masked. ScreenOn and Background start work, so boot.c runs them on
 * the caller's thread and stack. */
.section .text.fm_startup_xp5, "ax", %progbits
.balign 4

.global FM_StartupXp5_runRange
.type FM_StartupXp5_runRange, %function
FM_StartupXp5_runRange:
    cmp x0, x1
    b.eq .Lrun_done
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    stp x22, x23, [sp, #16]
    mov x23, sp
    mrs x22, daif
    msr daifset, #3
    adrp x9, x70mod_init_stack_end
    add x9, x9, :lo12:x70mod_init_stack_end
    mov sp, x9
    bl FM_Event_dispatchState
    mov sp, x23
    msr daif, x22
    ldp x22, x23, [sp, #16]
    ldp x29, x30, [sp], #32
.Lrun_done:
    ret
.size FM_StartupXp5_runRange, . - FM_StartupXp5_runRange

.global FM_StartupXp5_settingsHook
.type FM_StartupXp5_settingsHook, %function
FM_StartupXp5_settingsHook:
    stp x29, x30, [sp, #-80]!
    mov x29, sp
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    bl FM_StartupXp5_onSettings
    ldp x6, x7, [sp, #64]
    ldp x4, x5, [sp, #48]
    ldp x2, x3, [sp, #32]
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #80
    adrp x16, FM_StartupXp5_settingsCallee
    ldr x16, [x16, :lo12:FM_StartupXp5_settingsCallee]
    br x16
.size FM_StartupXp5_settingsHook, . - FM_StartupXp5_settingsHook

.global FM_StartupXp5_flashloaderHook
.type FM_StartupXp5_flashloaderHook, %function
FM_StartupXp5_flashloaderHook:
    stp x29, x30, [sp, #-80]!
    mov x29, sp
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    bl FM_StartupXp5_onScreenOn
    ldp x6, x7, [sp, #64]
    ldp x4, x5, [sp, #48]
    ldp x2, x3, [sp, #32]
    ldp x0, x1, [sp, #16]
    adrp x16, FM_StartupXp5_flashloaderCallee
    ldr x16, [x16, :lo12:FM_StartupXp5_flashloaderCallee]
    blr x16
    stp x0, x1, [sp, #16]
    bl FM_StartupXp5_onAfterFlashloader
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #80
    ret
.size FM_StartupXp5_flashloaderHook, . - FM_StartupXp5_flashloaderHook
