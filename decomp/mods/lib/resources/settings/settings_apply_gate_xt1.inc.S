/* X-T1 5.52 settings apply entry gate.
 *
 * X-T1 ui_apply_setting (main 0x01072458) enters with push {r4-r8,fp,lr}
 * (0xe92d49f0), not X70's {r4-r8,r10,fp,lr} (0xe92d4df0); the hook names both
 * entry words and the stock path replays the X-T1 push. Its bounded dispatcher
 * forwards ids past its table to a profile helper, so an unregistered id in the
 * reserved mod span keeps that native path and only registered ids reach the
 * mod handler. */
#include "x70mod.h"
#include "x70_stock_choice_limits.h"
#include "x70_mod_setting_ids.h"
.syntax unified
.arm

.macro apply_override_gate name, stock, reg, handler, override, trampoline, mask:vararg
.section .text.\name,"ax",%progbits
.balign 4
.global \name
.type \name,%function
\name:
    sub r12, \reg, #X70_MOD_SETTING_ID_FIRST
    cmp r12, #X70_MOD_SETTING_ID_RESERVED_SPAN
    bhs 1f
    /* The X-T1 stock lookup has observable failure-status behavior for an
     * unknown high ID. Only registered mod IDs belong to the mod handler. */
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

apply_override_gate x70_settings_apply_gate, ui_apply_setting, r0, x70_mod_setting_apply, x70_stock_override_apply, x70_settings_apply_stock, {r4-r8,r11,lr}
fm_hook_insn_target ui_apply_setting, x70_settings_apply_gate, 0xe92d4df0, 0xe92d49f0
