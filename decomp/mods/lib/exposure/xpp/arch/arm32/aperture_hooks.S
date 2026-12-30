#include "x70mod.h"
.syntax unified
.arm
.text

/* Preserve the stock function's arguments, condition flags and call frame.
 * The second push leaves a 32-byte aligned-size frame for the C call. */
.macro exposure_save
    push {r0-r3, r12, lr}
    mrs r12, apsr
    push {r12, lr}
.endm
.macro exposure_restore
    pop {r12, lr}
    msr apsr_nzcvq, r12
    pop {r0-r3, r12, lr}
.endm

.macro exposure_entry name
    .balign 4
    .global \name
    .type \name, %function
\name:
.endm

exposure_entry FM_ExposureXpp_legacyEntry
    exposure_save
    bl FM_ExposureXpp_apertureBound
    cmp r0, #0
    blt 1f
    exposure_restore
    mov r0, #0
    bx lr
1:
    exposure_restore
    push {r3, r4, fp, lr}
    add fp, sp, #12
    ldr pc, =lens_compat_legacy_update_site+8

.macro exposure_bound name, site
exposure_entry \name
    exposure_save
    bl FM_ExposureXpp_apertureBound
    cmp r0, #0
    blt 1f
    str r0, [sp, #8]
    exposure_restore
    bx lr
1:
    exposure_restore
    push {r3-r6, fp, lr}
    add fp, sp, #20
    ldr pc, =\site+8
.endm
exposure_bound FM_ExposureXpp_minimumEntry, exposure_metering_aperture_minimum_site
exposure_bound FM_ExposureXpp_maximumEntry, exposure_metering_aperture_maximum_site

fm_hook_long_branch lens_compat_legacy_update_site, FM_ExposureXpp_legacyEntry, 0xe92d4818, 0xe28db00c
fm_hook_long_branch exposure_metering_aperture_minimum_site, FM_ExposureXpp_minimumEntry, 0xe92d4878, 0xe28db014
fm_hook_long_branch exposure_metering_aperture_maximum_site, FM_ExposureXpp_maximumEntry, 0xe92d4878, 0xe28db014

.ltorg
.section .note.GNU-stack,"",%progbits
