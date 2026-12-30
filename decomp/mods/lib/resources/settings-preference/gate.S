#include "x70mod.h"
.syntax unified
.arm
/* The complete checked 16-byte forwarder is PUSH/MOV/BL/POP in both bodies. */
.section .text.x70_settings_preference_stock,"ax"
.global x70_settings_preference_stock
.type x70_settings_preference_stock,%function
x70_settings_preference_stock:
    push {fp,lr}
    b ui_setting_get_current_profile_value_forward+4
.size x70_settings_preference_stock,.-x70_settings_preference_stock
fm_hook_insn ui_setting_get_current_profile_value_forward, x70_settings_preference, 0xe92d4800
