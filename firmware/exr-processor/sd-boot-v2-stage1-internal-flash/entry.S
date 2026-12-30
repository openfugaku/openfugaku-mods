.syntax unified
#include "x70_ota_cycles.h"
.arm
.section .start,"ax",%progbits
.global exr2_nand_entry
.extern sd_boot_v2_autostart_main
.extern sd_boot_v2_autostart_config
.extern exr2_nand_save
.extern exr2_nand_firmware_id

/* Entered by the reset vector's literal load, so there is no return address.
 * Keep the stage-1 entry SP and APSR for stage 2 and for the stock resume. */
exr2_nand_entry:
    /* Start the stage-1 epoch before mounting the SD card. */
    mov r0, #7
    mcr p15, 0, r0, c9, c12, 0
    mov r0, #0x80000000
    mcr p15, 0, r0, c9, c12, 1
    isb
    ldr r2, =FM_BOOT_CYCLES_BASE
    mov r3, #0
    str r3, [r2]
    str r3, [r2, #4]
    ldr r2, =exr2_nand_save
    str sp, [r2]
    mrs r3, cpsr
    str r3, [r2, #4]
    bl sd_boot_v2_autostart_main
    cmp r0, #0
    beq resume_stock
    ldr r2, =exr2_nand_save
    ldr sp, [r2]
    ldr r3, [r2, #4]
    msr cpsr_fsxc, r3
    /* Stage 2 takes the firmware id from r0, so one card file serves every
     * body of this processor generation. The id is a NUL-terminated string
     * in this program's code space, filled by the block builder. */
    mov r1, r0
    ldr r0, =exr2_nand_firmware_id
    blx r1
    ldr r2, =exr2_nand_save
    ldr sp, [r2]
    ldr r3, [r2, #4]
    msr cpsr_fsxc, r3

resume_stock:
    ldr r2, =sd_boot_v2_autostart_config
    ldr r2, [r2, #20]
    bx r2
.ltorg
