#include "x70mod.h"
.syntax unified
.arm
.section .text.FM_CustomSlotsExr2CopyGate,"ax",%progbits
.global FM_CustomSlotsExr2CopyGate
.type FM_CustomSlotsExr2CopyGate,%function
FM_CustomSlotsExr2CopyGate:
    mov r3, sp
    push {r3,lr}
    str lr, [sp]  /* Fifth C argument; the saved r3 is caller-clobbered. */
    bl FM_CustomSlotsExr2CopyHook
    pop {r3,pc}
.size FM_CustomSlotsExr2CopyGate,.-FM_CustomSlotsExr2CopyGate

.section .text.FM_CustomSlotsExr2CopyStock,"ax",%progbits
.global FM_CustomSlotsExr2CopyStock
.type FM_CustomSlotsExr2CopyStock,%function
FM_CustomSlotsExr2CopyStock:
    push {r4-r7,r11,lr}
    b ui_backup_copy_profile_settings+4
.size FM_CustomSlotsExr2CopyStock,.-FM_CustomSlotsExr2CopyStock
fm_hook_insn ui_backup_copy_profile_settings, FM_CustomSlotsExr2CopyGate, 0xe92d48f0, FM_PHASE_MAIN
