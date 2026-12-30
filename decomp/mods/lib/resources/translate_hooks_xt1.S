/* X-T1 5.52 translate entry gate: the same hook as translate_hooks.S on
 * the X-T1 body, whose entry pushes r4-r6, r11 and lr (0xe92d4870) where
 * X70 also pushes r7 (0xe92d48f0). The stock path replays the X-T1 push
 * before resuming at entry+4. */
#include "x70mod.h"
.syntax unified
.arm
.section .text.x70_resources_translate_stock,"ax",%progbits
.balign 4
.global x70_resources_translate_stock
.type x70_resources_translate_stock,%function
x70_resources_translate_stock:
    push {r4-r6,r11,lr}
    b ui_translate_setting_value+4
.size x70_resources_translate_stock,.-x70_resources_translate_stock
fm_hook_insn_target ui_translate_setting_value, x70_resources_translate_setting, 0xe92d48f0, 0xe92d4870
