#include "handoff.h"
#include "reload.h"

.syntax unified
.arm

.macro report_failure role
fm_xpp_sd_handoff_\role\()_context:
    mov r1, #FM_XPP_SD_HANDOFF_CONTEXT
    b .Lerror_\role
.Ltimeout_\role:
    mov r1, #FM_XPP_SD_HANDOFF_TIMEOUT
    b .Lerror_\role
fm_xpp_sd_handoff_\role\()_failed:
.Lerror_\role:
    str r1, [r0, #FM_XPP_SD_HANDOFF_ERROR]
    dsb sy
fm_xpp_sd_handoff_\role\()_hold:
.Lhold_\role:
    cpsid if
    wfi
    b .Lhold_\role
.endm

.section .text.fm_xpp_sd_handoff_master,"ax",%progbits
.balign 4

/* Entered after the native cache shutdown, with no usable DDR stack.
 * The master never returns. The peer preserves the caller's registers
 * other than r0-r3 and ip so cancellation can continue in stock code. */
.global fm_xpp_sd_handoff_master
.type fm_xpp_sd_handoff_master,%function
fm_xpp_sd_handoff_master:
    cpsid if
    mrc p15, 0, ip, c0, c0, 5
    tst ip, #0xf
    bne fm_xpp_sd_handoff_master_context
    mrc p15, 0, ip, c1, c0, 0
    ldr r3, =0x1004
    tst ip, r3
    bne fm_xpp_sd_handoff_master_context
    cmp r2, #4
    blo .Lcopy_error
    cmp r2, #(FM_XPP_SD_RELOAD_MASTER - FM_XPP_SD_RELOAD_PEER)
    bhi .Lcopy_error
    tst r2, #3
    bne .Lcopy_error
    mov r4, r2
    ldr r3, =1000000
.Lwait_peer_in_ddr:
    ldr r2, [r0, #FM_XPP_SD_HANDOFF_ASLEEP]
    cmp r2, #1
    beq .Lpublish
    subs r3, r3, #1
    bne .Lwait_peer_in_ddr
    b .Ltimeout_master
.Lpublish:
fm_xpp_sd_handoff_master_ready:
    dmb sy
    ldr ip, =FM_XPP_SD_RELOAD_MASTER
    mov r2, #(FM_XPP_SD_HANDOFF_MASTER_BYTES / 4)
.Lcopy_master:
    ldr r3, [r1], #4
    str r3, [ip]
    ldr r5, [ip], #4
    cmp r3, r5
    bne .Lcopy_error
    subs r2, r2, #1
    bne .Lcopy_master
    ldr ip, =FM_XPP_SD_RELOAD_PEER
.Lcopy_peer:
    ldr r3, [r1], #4
    str r3, [ip]
    ldr r5, [ip], #4
    cmp r3, r5
    bne .Lcopy_error
    subs r4, r4, #4
    bne .Lcopy_peer
    dsb sy
    mov r1, #1
    str r1, [r0, #FM_XPP_SD_HANDOFF_PUBLISHED]
    dsb sy
    isb sy
    ldr pc, =FM_XPP_SD_RELOAD_MASTER
.Lcopy_error:
    mov r1, #FM_XPP_SD_HANDOFF_COPY
    b .Lerror_master
    report_failure master
.ltorg
.size fm_xpp_sd_handoff_master, . - fm_xpp_sd_handoff_master

.section .text.fm_xpp_sd_handoff_peer,"ax",%progbits
.balign 4
.global fm_xpp_sd_handoff_peer
.type fm_xpp_sd_handoff_peer,%function
fm_xpp_sd_handoff_peer:
    mrc p15, 0, ip, c0, c0, 5
    and ip, ip, #0xf
    cmp ip, #1
    bne fm_xpp_sd_handoff_peer_context
    mrc p15, 0, ip, c1, c0, 0
    ldr r3, =0x1004
    tst ip, r3
    bne fm_xpp_sd_handoff_peer_context
    mov r1, #1
    str r1, [r0, #FM_XPP_SD_HANDOFF_ASLEEP]
    dsb sy
    ldr r3, =1000000
.Lwait_publication:
    ldr r1, [r0, #FM_XPP_SD_HANDOFF_CANCELLED]
    cmp r1, #1
    bxeq lr
    ldr r1, [r0, #FM_XPP_SD_HANDOFF_PUBLISHED]
    cmp r1, #1
    beq .Lenter_peer
    ldr r1, [r0, #FM_XPP_SD_HANDOFF_ERROR]
    cmp r1, #0
    bne .Lhold_peer
    subs r3, r3, #1
    bne .Lwait_publication
    b .Ltimeout_peer
.Lenter_peer:
fm_xpp_sd_handoff_peer_ready:
    dsb sy
    isb sy
    ldr pc, =FM_XPP_SD_RELOAD_PEER
    report_failure peer
.ltorg
.size fm_xpp_sd_handoff_peer, . - fm_xpp_sd_handoff_peer
.section .note.GNU-stack,"",%progbits
