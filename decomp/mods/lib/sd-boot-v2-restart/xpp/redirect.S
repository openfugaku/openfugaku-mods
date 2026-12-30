#include "handoff.h"
#include "redirect.h"

.syntax unified
.arm
.section .text.fm_xpp_restart_redirects,"ax",%progbits
.balign 4

/* An instruction hook branches without setting LR. Re-create the stock
 * call's link address on both the regular and restart paths. */
.global fm_xpp_restart_terminal
.type fm_xpp_restart_terminal,%function
fm_xpp_restart_terminal:
    ldr lr, =xpp_restart_terminal_site + 4
    ldr ip, =fm_xpp_restart_gate
    ldr ip, [ip]
    cmp ip, #FM_XPP_SD_RESTART_ARMED
    ldrne pc, =xpp_restart_stock_poweroff
    ldr ip, =fm_xpp_restart_gate
    mov r0, #FM_XPP_SD_RESTART_COMMITTED
    str r0, [ip]
    mcr p15, 0, ip, c7, c10, 1       @ clean the gate before core 1 drops its cache
    dsb sy
    ldr pc, =xpp_restart_stock_suspend
.size fm_xpp_restart_terminal, . - fm_xpp_restart_terminal

.macro suspend_call name, site, stock
.global fm_xpp_restart_\name
.type fm_xpp_restart_\name,%function
fm_xpp_restart_\name:
    ldr lr, =\site + 4
    ldr ip, =fm_xpp_restart_gate
    ldr ip, [ip]
    cmp ip, #FM_XPP_SD_RESTART_COMMITTED
    ldrne pc, =\stock
    ldr ip, [fp, #-632]             @ native suspend's still-eligible flag
    cmp ip, #1
    ldrne pc, =\stock
    mov r0, #0
    bx lr
.size fm_xpp_restart_\name, . - fm_xpp_restart_\name
.endm

suspend_call mcu_sleep, xpp_restart_mcu_sleep_site, xpp_restart_stock_mcu_sleep
suspend_call gpio_sleep, xpp_restart_gpio_sleep_site, xpp_restart_stock_gpio_sleep
suspend_call clock_sleep, xpp_restart_clock_sleep_site, xpp_restart_stock_clock_sleep

.global fm_xpp_restart_peer
.type fm_xpp_restart_peer,%function
fm_xpp_restart_peer:
    ldr ip, =fm_xpp_restart_gate
    ldr ip, [ip]
    cmp ip, #FM_XPP_SD_RESTART_COMMITTED
    ldreq r0, =fm_xpp_restart_sync
    bleq fm_xpp_sd_handoff_peer
    wfi
    ldr pc, =xpp_restart_peer_site + 4
.size fm_xpp_restart_peer, . - fm_xpp_restart_peer

.global fm_xpp_restart_master
.type fm_xpp_restart_master,%function
fm_xpp_restart_master:
    ldr ip, =fm_xpp_restart_gate
    ldr ip, [ip]
    cmp ip, #FM_XPP_SD_RESTART_COMMITTED
    beq .Lpublish
    movw r3, #0xd040                @ displaced stock instruction
    ldr pc, =xpp_restart_master_site + 4
.Lpublish:
    ldr r0, =fm_xpp_restart_sync
    ldr r1, =fm_xpp_restart_staging
    orr r1, r1, #0x40000000         @ read staged DDR through the uncached alias
    ldr r2, =fm_xpp_restart_peer_bytes
    ldr r2, [r2]
    b fm_xpp_sd_handoff_master
.size fm_xpp_restart_master, . - fm_xpp_restart_master

.global fm_xpp_restart_early_wake
.type fm_xpp_restart_early_wake,%function
fm_xpp_restart_early_wake:
    ldr r3, =xpp_restart_stock_early_wake
    b .Lcancel
.size fm_xpp_restart_early_wake, . - fm_xpp_restart_early_wake

.global fm_xpp_restart_skip_sleep
.type fm_xpp_restart_skip_sleep,%function
fm_xpp_restart_skip_sleep:
    ldreq pc, =xpp_restart_skip_sleep_site + 4  @ condition from the displaced BNE
    ldr r3, =xpp_restart_stock_skip_sleep
.Lcancel:
    ldr ip, =fm_xpp_restart_gate
    ldr ip, [ip]
    cmp ip, #FM_XPP_SD_RESTART_COMMITTED
    bxne r3
    ldr ip, =fm_xpp_restart_sync
    mov r1, #1
    str r1, [ip, #FM_XPP_SD_HANDOFF_CANCELLED]
    mcr p15, 0, ip, c7, c10, 1
    dsb sy
    ldr ip, =fm_xpp_restart_gate
    mov r1, #FM_XPP_SD_RESTART_CANCELLED
    str r1, [ip]
    mcr p15, 0, ip, c7, c10, 1
    dsb sy
    bx r3
.size fm_xpp_restart_skip_sleep, . - fm_xpp_restart_skip_sleep
.ltorg
.section .note.GNU-stack,"",%progbits
