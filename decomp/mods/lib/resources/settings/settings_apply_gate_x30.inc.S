/* Authored X30 1.03 settings apply gate.
 *
 * X30 ui_apply_setting (main 0x010bc388) enters with push {r3-r8,fp,lr}
 * (0xe92d49f8), which X70's {r4-r8,r10,fp,lr} entry hook cannot accept. Its
 * frame setup at +4, add fp,sp,#0x1c (0xe28db01c), equals X70's, so the gate
 * replaces that instruction instead. It runs after the stock push: routed IDs
 * unwind the pushed frame first, and stock IDs finish the frame setup and
 * resume at +8. r0-r2 are untouched by the stock push.
 */
#include "x70mod.h"
#include "x70_stock_choice_limits.h"
.syntax unified
.arm

.section .text.x70_settings_apply_gate,"ax",%progbits
.balign 4
.global x70_settings_apply_gate
.type x70_settings_apply_gate,%function
x70_settings_apply_gate:
    sub r12, r0, #0x7000
    cmp r12, #0xff
    bls 1f
    .irp slot, X70_STOCK_CHOICE_OFFSETS
    ldr r12, =x70_stock_override_ids+\slot
    ldr r12, [r12]
    cmp r0, r12
    beq 2f
    .endr
    add fp, sp, #0x1c
    b ui_apply_setting+8
1:
    pop {r3-r8,fp,lr}
    b x70_mod_setting_apply
2:
    pop {r3-r8,fp,lr}
    b x70_stock_override_apply
.ltorg
.size x70_settings_apply_gate,.-x70_settings_apply_gate

.global x70_settings_apply_stock
.type x70_settings_apply_stock,%function
x70_settings_apply_stock:
    push {r3-r8,fp,lr}
    add fp, sp, #0x1c
    b ui_apply_setting+8
.size x70_settings_apply_stock,.-x70_settings_apply_stock

fm_hook_insn ui_apply_setting+4, x70_settings_apply_gate, 0xe28db01c
