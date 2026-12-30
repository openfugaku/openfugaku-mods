/* Shared settings gates replay the verified stock prologue, then stock +4.
 * Current-value entry gates are selected by target-specific libraries.
 * Availability also dispatches registered (parent setting, mod row key)
 * pairs, then delegates unowned stock IDs through its explicit trampoline. */
#include "x70mod.h"
#include "x70_stock_choice_limits.h"
#include "x70_mod_setting_ids.h"
#include "x70mod_target.h"
/* Translate-form bodies install the C gates (gates.c, hooks.c) instead. */
#if X70MOD_SETTINGS_TRANSLATE_FORM != 1
.syntax unified
.arm
.macro gate name, stock, reg, handler, mask:vararg
.section .text.\name,"ax",%progbits
.balign 4
.global \name
.type \name,%function
\name:
    sub r12, \reg, #X70_MOD_SETTING_ID_FIRST
    cmp r12, #X70_MOD_SETTING_ID_RESERVED_SPAN
    blo \handler
    push \mask
    b \stock+4
.size \name,.-\name
.endm

/* As gate, and a stock setting with mod choices appended
 * (X70_STOCK_CHOICE) goes to override; its stock values
 * re-enter stock through the trampoline. Schema-bounded registry slots; zero is empty
 * and the override handler then also falls back to stock. */
.macro override_gate name, stock, reg, handler, override, trampoline, mask:vararg
.section .text.\name,"ax",%progbits
.balign 4
.global \name
.type \name,%function
\name:
    sub r12, \reg, #X70_MOD_SETTING_ID_FIRST
    cmp r12, #X70_MOD_SETTING_ID_RESERVED_SPAN
    blo \handler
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

.section .text.x70_settings_profile_gate,"ax",%progbits
.balign 4
.global x70_settings_profile_gate
.type x70_settings_profile_gate,%function
x70_settings_profile_gate:
    ldr r12, =x70_settings_profile_ready_target
    ldr r12, [r12]
    cmp r12, #0
    bxne r12
    /* No mod setting is registered yet. Refuse reserved IDs and retain the
     * stock path for stock IDs until the main-phase dispatcher is ready. */
    sub r12, r0, #X70_MOD_SETTING_ID_FIRST
    cmp r12, #X70_MOD_SETTING_ID_RESERVED_SPAN
    mvnlo r0, #0
    bxlo lr
    push {r4-r7,r11,lr}
    b ui_setting_set_current_profile_value+4
.ltorg
.size x70_settings_profile_gate,.-x70_settings_profile_gate
override_gate x70_settings_profile_ready, ui_setting_set_current_profile_value, r0, x70_mod_setting_set_profile, x70_stock_override_set_profile, x70_settings_profile_stock, {r4-r7,r11,lr}
fm_hook_insn ui_setting_set_current_profile_value, x70_settings_profile_gate, 0xe92d48f0
gate x70_settings_override_gate, overlay_choice_setting_available, r1, x70_mod_setting_override, {r4-r11}
fm_hook_insn overlay_choice_setting_available, x70_settings_override_gate, 0xe92d0ff0

#include "settings_availability.h"

override_gate x70_settings_lookup_gate, ui_setting_lookup_available, r1, x70_mod_setting_lookup, x70_stock_override_lookup, x70_settings_lookup_stock, {r3,r4,r11,lr}
fm_hook_insn ui_setting_lookup_available, x70_settings_lookup_gate, 0xe92d4818
/* Notify external preview owners, then preserve the native input copy. */
.section .text.x70_settings_input_gate,"ax",%progbits
.global x70_settings_input_gate
.type x70_settings_input_gate,%function
x70_settings_input_gate:
    b x70_settings_input_dispatch
.global x70_settings_input_stock
.type x70_settings_input_stock,%function
x70_settings_input_stock:
    push {r3,r4,r11,lr}
    b ui_menu_update_input_state+4
.size x70_settings_input_gate,.-x70_settings_input_gate
fm_hook_insn ui_menu_update_input_state, x70_settings_input_gate, 0xe92d4818
#endif
