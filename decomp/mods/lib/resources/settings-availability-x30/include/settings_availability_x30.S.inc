/* X30 1.03 settings availability gate (assembly; included by settings_hooks.S).
 *
 * The first four instructions of X30 ui_setting_availability (main 0x010c0698)
 * differ from X70's (0x01087430). Its fifth (0xe1a06001) is the same, so the gate replaces that one: it unwinds the
 * stock frame and enters the mod dispatcher with r0/r1 unchanged; the stock
 * trampoline replays the first five instructions and resumes at +0x14. */
.section .text.x70_settings_availability_gate,"ax",%progbits
.global x70_settings_availability_gate
.type x70_settings_availability_gate,%function
x70_settings_availability_gate:
    sub sp, fp, #0x18
    pop {r4-r8,r11,lr}
    b x70_mod_setting_availability
.global x70_settings_availability_stock
.type x70_settings_availability_stock,%function
x70_settings_availability_stock:
    push {r4-r8,r11,lr}
    add r11, sp, #0x18
    sub sp, sp, #0x134
    mov r7, r0
    mov r6, r1
    b ui_setting_availability+0x14
.size x70_settings_availability_gate,.-x70_settings_availability_gate
fm_hook_insn ui_setting_availability+0x10, x70_settings_availability_gate, 0xe1a06001
