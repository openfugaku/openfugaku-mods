/* Replace the existing translate call-site hook with an entry gate.
 * Replay the verified original push before resuming stock at entry+4. */
#include "x70mod.h"
.syntax unified
.arm
.section .text.x70_resources_translate_stock,"ax",%progbits
.balign 4
.global x70_resources_translate_stock
.type x70_resources_translate_stock,%function
x70_resources_translate_stock:
    push {r4-r7,r11,lr}
    b ui_translate_setting_value+4
.size x70_resources_translate_stock,.-x70_resources_translate_stock
fm_hook_insn ui_translate_setting_value, x70_resources_translate_setting, 0xe92d48f0
