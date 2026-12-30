#include "x70mod.h"
#include "x70_stock_choice_limits.h"
#include "x70_mod_setting_ids.h"
.syntax unified
.arm

.macro registered_override_gate name, stock, reg, handler, override, trampoline, mask:vararg
.section .text.\name,"ax",%progbits
.balign 4
.global \name
.type \name,%function
\name:
    sub r12, \reg, #X70_MOD_SETTING_ID_FIRST
    cmp r12, #X70_MOD_SETTING_ID_RESERVED_SPAN
    bhs 1f
    /* Preserve the query while checking ownership; unknown reserved IDs
     * retain the native X-T1 current-value behavior. */
    push {r0,r1,r2,lr}
    bl x70_mod_setting_gate_owns
    cmp r0, #0
    pop {r0,r1,r2,lr}
    bne \handler
    b \trampoline
1:
    .irp slot, X70_STOCK_CHOICE_OFFSETS
    ldr r12, =x70_stock_override_ids+\slot
    ldr r12, [r12]
    cmp \reg, r12
    beq \override
    .endr
    push \mask
    b \stock+4
.ltorg
.size \name,.-\name
.global \trampoline
.type \trampoline,%function
\trampoline:
    push \mask
    b \stock+4
.size \trampoline,.-\trampoline
.endm

registered_override_gate x70_settings_current_gate, ui_setting_current_value, r0, x70_mod_setting_current, x70_stock_override_current, x70_settings_current_stock, {r4-r8,r10,r11,lr}
fm_hook_insn ui_setting_current_value, x70_settings_current_gate, 0xe92d4df0
