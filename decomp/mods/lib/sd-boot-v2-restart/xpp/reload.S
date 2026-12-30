#include "reload.h"

/* X-T20 2.11 Agate ROM, firmware/x-processor-pro/sd-boot-v2-loader/rom-api.json.
 * The mount object and stack match the ROM's own physical SRAM layout. */
.equ ROM_MOUNT, 0xfff02548
.equ ROM_OPEN, 0xfff027b8
.equ ROM_READ, 0xfff02880
.equ ROM_FILESYSTEM, 0xfff0df0c
.equ SD_PRESENT_STATE, 0xfff92224
.equ DRAM_WRITE_ALIAS, 0x40000000

.equ RESULT, 0
.equ SIZE, 4
.equ CRC, 8
.equ ACTUAL, 12
.equ BYTES_READ, 16
.equ ROM_STATUS, 20
.equ PEER_READY, 24
.equ MASTER_READY, 28
.equ PEER_ERROR, 32

.syntax unified
.arm
.section .text.fm_xpp_sd_reload,"ax",%progbits
.balign 4
.global fm_xpp_sd_reload_start, fm_xpp_sd_reload_end
.global fm_xpp_sd_reload_verified, fm_xpp_sd_reload_failed
.hidden fm_xpp_sd_reload_verified, fm_xpp_sd_reload_failed
.type fm_xpp_sd_reload_start,%function
fm_xpp_sd_reload_start:
    cpsid if
    ldr r4, =FM_XPP_SD_RELOAD_STATE
    mrc p15, 0, r0, c0, c0, 5       @ MPIDR
    tst r0, #0xf
    bne .Lcontext
    mrc p15, 0, r0, c1, c0, 0       @ SCTLR
    ldr r1, =0x1004                  @ native suspend cleared I and C
    tst r0, r1
    bne .Lcontext
    bic r0, r0, #1                   @ SRAM is identity mapped
    bic r0, r0, #0x800
    dsb sy
    mcr p15, 0, r0, c1, c0, 0
    isb sy
    ldr sp, =FM_XPP_SD_RELOAD_STACK

    ldr r5, [r4, #SIZE]
    cmp r5, #4
    blo .Lsize
    cmp r5, #FM_XPP_SD_RELOAD_LIMIT
    bhi .Lsize
    mov r0, #FM_XPP_SD_RELOAD_READY
    str r0, [r4, #RESULT]
    str r0, [r4, #MASTER_READY]
    dsb sy
    ldr r1, =1000000
.Lwait_peer:
    ldr r0, [r4, #PEER_READY]
    cmp r0, #1
    beq .Lstorage
    ldr r0, [r4, #PEER_ERROR]
    cmp r0, #0
    bne .Lpeer_failed
    subs r1, r1, #1
    bne .Lwait_peer
.Lpeer_failed:
    mov r0, #FM_XPP_SD_RELOAD_PEER_FAILED
    b .Lfail
.Lstorage:
    dmb sy
    ldr r0, =SD_PRESENT_STATE
    ldr r0, [r0]
    tst r0, #7                       @ command and data inhibit, DAT active
    bne .Lbusy

    mov r0, #0
    ldr r1, =ROM_FILESYSTEM
    ldr ip, =ROM_MOUNT
    blx ip
    str r0, [r4, #ROM_STATUS]
    cmp r0, #0
    bne .Lmount
    mov r0, #0
    adr r1, .Lfilename
    ldr ip, =ROM_OPEN
    blx ip
    str r0, [r4, #ROM_STATUS]
    cmp r0, #0
    bne .Lopen
    ldr r0, =ROM_FILESYSTEM
    ldr r0, [r0, #0x20]              @ byte count of the opened file
    cmp r0, r5
    bne .Lsize

    ldr r6, =DRAM_WRITE_ALIAS
.Lread_next:
    mov r7, #32768
    cmp r5, r7
    movlo r7, r5
    mov r0, #0
    strh r0, [r4, #ACTUAL]
    mov r1, r6
    mov r2, r7
    add r3, r4, #ACTUAL
    ldr ip, =ROM_READ
    blx ip
    str r0, [r4, #ROM_STATUS]
    cmp r0, #0
    bne .Lread_error
    ldrh r0, [r4, #ACTUAL]
    cmp r0, r7
    bne .Lshort
    add r6, r6, r7
    ldr r0, [r4, #BYTES_READ]
    add r0, r0, r7
    str r0, [r4, #BYTES_READ]
    subs r5, r5, r7
    bne .Lread_next

    dsb sy
    ldr r6, =DRAM_WRITE_ALIAS
    ldr r5, [r4, #SIZE]
    mvn r0, #0
    ldr r3, =0xedb88320
.Lcrc_byte:
    ldrb r1, [r6], #1
    eor r0, r0, r1
    mov r2, #8
.Lcrc_bit:
    lsrs r0, r0, #1
    eorcs r0, r0, r3
    subs r2, r2, #1
    bne .Lcrc_bit
    subs r5, r5, #1
    bne .Lcrc_byte
    mvn r0, r0
    ldr r1, [r4, #CRC]
    cmp r0, r1
    bne .Lbad_crc

    ldr r1, =DRAM_WRITE_ALIAS
    ldr r1, [r1]
    mov r0, #0
    ldr r2, [r0]
    cmp r1, r2
    bne .Lalias
    mov r1, #FM_XPP_SD_RELOAD_VERIFIED
    str r1, [r4, #RESULT]
fm_xpp_sd_reload_verified:
    dsb sy
    mcr p15, 0, r0, c7, c5, 0       @ invalidate the instruction side
    mcr p15, 0, r0, c7, c5, 6
    dsb sy
    isb sy
    bx r0

.Lcontext:    mov r0, #FM_XPP_SD_RELOAD_CONTEXT
              b .Lfail
.Lmount:      mov r0, #FM_XPP_SD_RELOAD_MOUNT
              b .Lfail
.Lopen:       mov r0, #FM_XPP_SD_RELOAD_OPEN
              b .Lfail
.Lsize:       mov r0, #FM_XPP_SD_RELOAD_SIZE
              b .Lfail
.Lread_error: mov r0, #FM_XPP_SD_RELOAD_READ
              b .Lfail
.Lshort:      mov r0, #FM_XPP_SD_RELOAD_SHORT
              b .Lfail
.Lbad_crc:    mov r0, #FM_XPP_SD_RELOAD_CRC
              b .Lfail
.Lbusy:       mov r0, #FM_XPP_SD_RELOAD_BUSY
              b .Lfail
.Lalias:      mov r0, #FM_XPP_SD_RELOAD_ALIAS
.Lfail:
    str r0, [r4, #RESULT]
    dsb sy
fm_xpp_sd_reload_failed:
.Lhold:
    wfi
    b .Lhold
.Lfilename:
    .asciz "ffboot.bin"
.balign 4
.ltorg
fm_xpp_sd_reload_end:
.size fm_xpp_sd_reload_start, . - fm_xpp_sd_reload_start

/* Core 1 runs from SRAM after native shutdown and publication by core 0.
 * Banked GICv2 PPIs and the CPU interface here affect only core 1. */
.equ GICD_DISABLE, 0xffff1180
.equ GICC, 0xffff2000
.equ ROM_PEER_WAIT, 0xfff00240

.section .text.fm_xpp_sd_reload_peer,"ax",%progbits
.balign 4
.global fm_xpp_sd_reload_peer_start, fm_xpp_sd_reload_peer_end
.global fm_xpp_sd_reload_peer_failed
.hidden fm_xpp_sd_reload_peer_failed
.type fm_xpp_sd_reload_peer_start,%function
fm_xpp_sd_reload_peer_start:
    cpsid if
    ldr r4, =FM_XPP_SD_RELOAD_STATE
    mrc p15, 0, r0, c0, c0, 5       @ MPIDR
    and r0, r0, #0xf
    cmp r0, #1
    bne .Lpeer_context
    mrc p15, 0, r0, c1, c0, 0       @ SCTLR
    ldr r1, =0x1004
    tst r0, r1
    bne .Lpeer_context
    bic r0, r0, #1
    bic r0, r0, #0x800
    dsb sy
    mcr p15, 0, r0, c1, c0, 0
    isb sy

    ldr r1, =1000000
.Lwait_master:
    ldr r0, [r4, #MASTER_READY]
    cmp r0, #1
    beq .Ldrain_irqs
    subs r1, r1, #1
    bne .Lwait_master
    mov r0, #FM_XPP_SD_RELOAD_PEER_TIMEOUT
    b .Lpublish_peer_error

.Ldrain_irqs:
    dmb sy
    ldr r0, =GICD_DISABLE
    ldr r1, =0xffff0000             @ disable PPIs, SGIs stay enabled
    str r1, [r0]
    ldr r0, =GICC
    mov r1, #3                      @ enable both groups
    str r1, [r0]
    mov r1, #0xff
    str r1, [r0, #4]                @ accept all pending priorities
    dsb sy
    ldr r3, =0x3ff
    mov r2, #128
.Lack:
    ldr r1, [r0, #0xc]
    and ip, r1, r3
    cmp ip, r3
    beq .Lpark_peer
    str r1, [r0, #0x10]
    subs r2, r2, #1
    bne .Lack
    mov r0, #FM_XPP_SD_RELOAD_PEER_IRQS
    b .Lpublish_peer_error

.Lpark_peer:
    mov r0, #1
    str r0, [r4, #PEER_READY]
    dsb sy
    ldr pc, =ROM_PEER_WAIT

.Lpeer_context:
    mov r0, #FM_XPP_SD_RELOAD_PEER_CONTEXT
.Lpublish_peer_error:
    str r0, [r4, #PEER_ERROR]
    dsb sy
fm_xpp_sd_reload_peer_failed:
.Lhold_peer:
    wfi
    b .Lhold_peer
.ltorg
fm_xpp_sd_reload_peer_end:
.size fm_xpp_sd_reload_peer_start, . - fm_xpp_sd_reload_peer_start
.section .note.GNU-stack,"",%progbits
