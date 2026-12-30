#include "x70mod.h"
.syntax unified
.arm
.text

/* Preserve the interrupted instruction's registers and condition flags. */
.macro hdmi_store name, stock, offset
.global \name
.type \name, %function
\name:
    push {r0-r3,r12,lr}
    mrs r12, cpsr
    push {r12,lr}
    ldr r0, [r3, #0x14]
    str r2, [r3, #0x14]
    mov r1, r2
    bl FM_Screen_stateStored
    pop {r12,lr}
    msr cpsr_f, r12
    pop {r0-r3,r12,lr}
    b \stock+\offset+4
.size \name, .-\name
fm_hook_insn \stock+\offset, \name, 0xe5832014
.endm

hdmi_store FM_hdmiActiveStore, hdmi_enter_active_state, 0x2c
hdmi_store FM_hdmiResetStore, hdmi_reset_link, 0x3c
