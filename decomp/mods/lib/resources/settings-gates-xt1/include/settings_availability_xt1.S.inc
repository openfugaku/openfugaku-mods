/* X-T1 5.52 settings availability entry gate (assembly; included by
 * settings_hooks.S).
 *
 * X-T1 ui_setting_availability (main 0x0107b890) enters with
 * push {r4-r10,fp,lr} (0xe92d4ff0), not X70's {r4-r8,r10,fp,lr}
 * (0xe92d4df0), and none of its first five instructions equals X70's. The
 * hook names both entry words; the stock trampoline replays the X-T1 push.
 *
 * Its switch covers setting ids 0x5-0x39a. Any other id reaches a default
 * that asks a stock table (bl 0x838c54) rather than answering "hidden", so,
 * as in the X-T1 current-value gate, an unregistered id in the reserved mod
 * span keeps that native answer and only registered ids reach the mod
 * dispatcher. Ids outside the span (stock parents of mod rows) always do. */
.section .text.x70_settings_availability_gate,"ax",%progbits
.balign 4
.global x70_settings_availability_gate
.type x70_settings_availability_gate,%function
x70_settings_availability_gate:
    sub r12, r0, #X70_MOD_SETTING_ID_FIRST
    cmp r12, #X70_MOD_SETTING_ID_RESERVED_SPAN
    bhs x70_mod_setting_availability
    push {r0,r1,r2,lr}
    bl x70_mod_setting_gate_owns
    cmp r0, #0
    pop {r0,r1,r2,lr}
    bne x70_mod_setting_availability
.global x70_settings_availability_stock
.type x70_settings_availability_stock,%function
x70_settings_availability_stock:
    push {r4-r10,r11,lr}
    b ui_setting_availability+4
.size x70_settings_availability_gate,.-x70_settings_availability_gate
fm_hook_insn_target ui_setting_availability, x70_settings_availability_gate, 0xe92d4df0, 0xe92d4ff0
