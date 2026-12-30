#include "x70mod.h"
.syntax unified
.arm
.text

.macro link_entry name
    .balign 4
    .global \name
    .type \name, %function
\name:
.endm
.macro link_save
    push {r0-r3, r12, lr}
    mrs r12, apsr
    push {r12, lr}
.endm
.macro link_restore
    pop {r12, lr}
    msr apsr_nzcvq, r12
    pop {r0-r3, r12, lr}
.endm

link_entry FM_LensLinkXpp_captureEntry
    link_save
    bl FM_LensLinkXpp_capture
    link_restore
    push {r4-r11, lr}
    add fp, sp, #32
    ldr pc, =lens_compat_capture_site+8

.macro startup_entry name, site, second
link_entry \name
    link_save
    mov r0, r3
    bl FM_LensLinkXpp_startup
    str r0, [sp, #20]
    link_restore
    str r3, [fp, #-0x34]
    \second
    ldr pc, =\site+8
.endm
startup_entry FM_LensLinkXpp_bodyZeroEntry, lens_compat_body_zero_site, "mov r3, #0"
startup_entry FM_LensLinkXpp_bodyOnesEntry, lens_compat_body_ones_site, "mvn r3, #0"

link_entry FM_LensLinkXpp_pollEntry
    link_save
    bl FM_LensLink_shouldPoll
    cmp r0, #0
    beq 1f
    link_restore
    ldr r3, =lens_compat_link_state
    /* Pass only the enable gate. Stock still checks its inhibit byte. */
    ldr pc, =lens_link_poll_gate_pass
1:
    link_restore
    ldr r3, =lens_compat_link_state
    ldr pc, =lens_compat_poll_site+8

link_entry FM_LensLinkXpp_startupSubmitEntry
    link_save
    bl FM_LensLinkXpp_startupCallback
    str r0, [sp, #12]
    link_restore
    push {r4, r5, fp, lr}
    add fp, sp, #12
    ldr pc, =lens_link_startup_submit_site+8

link_entry FM_LensLinkXpp_startupSubmitResultEntry
    link_save
    mov r1, r5
    bl FM_LensLinkXpp_startupSubmitResult
    link_restore
    cmp r0, #0
    ldreq pc, =lens_link_startup_submit_result_site+24
    ldr pc, =lens_link_startup_submit_result_site+8

link_entry FM_LensLinkXpp_submitEntry
    link_save
    bl FM_LensLinkXpp_submit
    cmp r1, #0
    beq 1f
    str r0, [sp, #8]
    link_restore
    ldr lr, =lens_link_status_submit_site+4
    ldr r3, =lens_compat_link_state
    /* The full named address replaces the displaced movw/movt pair. */
    ldr pc, =lens_link_status_submit_site+12
1:
    link_restore
    /* No submission: skip stock marking a newly enqueued query. */
    ldr pc, =lens_link_status_poll_skip

link_entry FM_LensLinkXpp_submitResultEntry
    link_save
    mov r1, r6
    bl FM_LensLinkXpp_submitResult
    link_restore
    cmp r0, #0
    ldreq pc, =lens_link_status_submit_result_site+24
    ldr pc, =lens_link_status_submit_result_site+8

link_entry FM_LensLinkXpp_completionEntry
    push {r4, r5, r12, lr}
    ldr r12, =lens_focus_unavailable
    blx r12
    link_save
    mov r1, r5
    bl FM_LensLinkXpp_complete
    cmp r0, #0
    beq 1f
    link_restore
    pop {r4, r5, r12, lr}
    ldr lr, =lens_compat_completion_site+4
    cmp r5, #0
    mov r0, #1
    mov r2, #0
    ldr r3, =lens_compat_lens_state
    ldr pc, =lens_link_preparation_callback_continue
1:
    link_restore
    pop {r4, r5, r12, lr}
    ldr lr, =lens_compat_completion_site+4
    cmp r0, #0
    ldr pc, =lens_compat_completion_site+8

link_entry FM_LensLinkXpp_serviceResetEntry
    link_save
    bl FM_LensLinkXpp_reset
    link_restore
    ldr r3, =lens_link_service_state
    ldr pc, =lens_link_reset_service_site+8

/* Observe only the actual direct cleanup blocks, after the native reset
 * predicates and synchronous notification have selected them. */
.macro cleanup_entry name, site
link_entry \name
    link_save
    bl FM_LensLinkXpp_reset
    link_restore
    ldr r4, =lens_compat_link_state
    ldr pc, =\site+8
.endm
cleanup_entry FM_LensLinkXpp_event9CleanupEntry, lens_link_event9_cleanup_site
cleanup_entry FM_LensLinkXpp_event10CleanupEntry, lens_link_event10_cleanup_site

fm_hook_long_branch lens_link_startup_submit_site, FM_LensLinkXpp_startupSubmitEntry, 0xe92d4830, 0xe28db00c
fm_hook_long_branch lens_link_startup_submit_result_site, FM_LensLinkXpp_startupSubmitResultEntry, 0xe3500000, 0x0a000003
fm_hook_long_branch lens_compat_capture_site, FM_LensLinkXpp_captureEntry, 0xe92d4ff0, 0xe28db020
fm_hook_long_branch lens_compat_body_zero_site, FM_LensLinkXpp_bodyZeroEntry, 0xe50b3034, 0xe3a03000
fm_hook_long_branch lens_compat_body_ones_site, FM_LensLinkXpp_bodyOnesEntry, 0xe50b3034, 0xe3e03000
fm_hook_long_branch lens_compat_poll_site, FM_LensLinkXpp_pollEntry, 0xe303309c, 0xe340311c
fm_hook_long_branch lens_link_status_submit_site, FM_LensLinkXpp_submitEntry, 0xebffd767, 0xe303309c
fm_hook_long_branch lens_link_status_submit_result_site, FM_LensLinkXpp_submitResultEntry, 0xe3500000, 0x0a000003
fm_hook_long_branch lens_compat_completion_site, FM_LensLinkXpp_completionEntry, 0xebff3a4d, 0xe3500000
fm_hook_long_branch lens_link_reset_service_site, FM_LensLinkXpp_serviceResetEntry, 0xe30a308c, 0xe340311b
fm_hook_long_branch lens_link_event9_cleanup_site, FM_LensLinkXpp_event9CleanupEntry, 0xe303409c, 0xe340411c
fm_hook_long_branch lens_link_event10_cleanup_site, FM_LensLinkXpp_event10CleanupEntry, 0xe303409c, 0xe340411c

.ltorg
.section .note.GNU-stack,"",%progbits
