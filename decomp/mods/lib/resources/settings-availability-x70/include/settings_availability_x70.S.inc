/* X70-family settings availability entry gate (assembly; included by
 * settings_hooks.S): the hook replaces the {r4-r8,r10,fp,lr} entry push. */
.section .text.x70_settings_availability_gate,"ax",%progbits
.global x70_settings_availability_gate
.type x70_settings_availability_gate,%function
x70_settings_availability_gate:
    /* A stock parent setting can name a mod row with a low row key. Lookup
     * the registered (parent,key) pair, then enter stock through the original
     * prologue if no mod owns it. This also covers SETUP and nested cards. */
    b x70_mod_setting_availability
.global x70_settings_availability_stock
.type x70_settings_availability_stock,%function
x70_settings_availability_stock:
    push {r4-r8,r10,r11,lr}
    b ui_setting_availability+4
.size x70_settings_availability_gate,.-x70_settings_availability_gate
fm_hook_insn ui_setting_availability, x70_settings_availability_gate, 0xe92d4df0
