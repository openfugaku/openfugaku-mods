#include "x70mod.h"
#include "x70_mod_setting_ids.h"
.syntax unified
.arm

.macro registered_mode_flag_gate name, stock
.section .text.\name,"ax",%progbits
.balign 4
.global \name
.type \name,%function
\name:
    /* Compare in r0 so the caller's r12 survives this gate. */
    cmp r0, #X70_MOD_SETTING_ID_FIRST
    blo 1f
    cmp r0, #(X70_MOD_SETTING_ID_FIRST + X70_MOD_SETTING_ID_SPAN)
    bhs 1f
    /* The callback path can forward unclassified IDs. Skip only registered
     * mod IDs; preserve the full call state around the registry query. */
    push {r0-r3,r12,lr}
    bl x70_mod_setting_is_registered
    cmp r0, #0
    pop {r0-r3,r12,lr}
    bne 2f
1:
    /* These XT1 stock entries begin with this exact four-register frame. */
    push {r4,r5,r11,lr}
    b \stock+4
2:
    bx lr
.size \name,.-\name
fm_hook_insn \stock, \name, 0xe92d4830
.endm

registered_mode_flag_gate x70_settings_mode_flag_set_gate, ui_setting_mode_flag_set
registered_mode_flag_gate x70_settings_mode_flag_clear_gate, ui_setting_mode_flag_clear
