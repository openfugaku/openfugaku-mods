#include "x70mod.h"
.syntax unified
.arm
.macro bank_gate symbol, name, instruction, regs:vararg
.section .text.FM_CustomSlotsXp4\name\()Gate,"ax",%progbits
.global FM_CustomSlotsXp4\name\()Gate
.type FM_CustomSlotsXp4\name\()Gate,%function
FM_CustomSlotsXp4\name\()Gate:
    ldr r12, =FM_CustomSlotsXp4\name\()Hook   /* bx interworks when the mods are Thumb */
    bx r12
    .ltorg
.size FM_CustomSlotsXp4\name\()Gate,.-FM_CustomSlotsXp4\name\()Gate

.section .text.FM_CustomSlotsXp4\name\()Stock,"ax",%progbits
.global FM_CustomSlotsXp4\name\()Stock
.type FM_CustomSlotsXp4\name\()Stock,%function
FM_CustomSlotsXp4\name\()Stock:
    push {\regs}
    ldr pc, =\symbol+4
    .ltorg
.size FM_CustomSlotsXp4\name\()Stock,.-FM_CustomSlotsXp4\name\()Stock
fm_hook_insn \symbol, FM_CustomSlotsXp4\name\()Gate, \instruction, FM_PHASE_MAIN
.endm

bank_gate custom_setting_save, Save, 0xe92d4800, r11,lr
bank_gate custom_setting_recall, Recall, 0xe92d4830, r4,r5,r11,lr
bank_gate custom_setting_edit_load, Edit, 0xe92d4830, r4,r5,r11,lr
bank_gate custom_setting_edit_restore, Restore, 0xe92d4800, r11,lr
bank_gate custom_setting_edit_current, Current, 0xe92d4830, r4,r5,r11,lr
bank_gate custom_setting_base, Base, 0xe92d4830, r4,r5,r11,lr

.section .text.FM_CustomSlotsXp4CopyGate,"ax",%progbits
.global FM_CustomSlotsXp4CopyGate
.type FM_CustomSlotsXp4CopyGate,%function
FM_CustomSlotsXp4CopyGate:
    ldr r12, =ui_backup_copy_profile+12
    cmp lr, r12
    ldreq r3, [sp,#4]
    movne r3, #0
    ldr r12, =FM_CustomSlotsXp4CopyHook
    bx r12
    .ltorg
.size FM_CustomSlotsXp4CopyGate,.-FM_CustomSlotsXp4CopyGate

.section .text.FM_CustomSlotsXp4CopyStock,"ax",%progbits
.global FM_CustomSlotsXp4CopyStock
.type FM_CustomSlotsXp4CopyStock,%function
FM_CustomSlotsXp4CopyStock:
    push {r4-r7,r11,lr}
    ldr pc, =custom_profile_copy+4
    .ltorg
.size FM_CustomSlotsXp4CopyStock,.-FM_CustomSlotsXp4CopyStock
fm_hook_insn custom_profile_copy, FM_CustomSlotsXp4CopyGate, 0xe92d48f0, FM_PHASE_MAIN

/* The X-T3 SD image linker verifies the original BL instruction at each site. */
x70mod_code_record X70MOD_KIND_BL, custom_bank_journal_flush+0x94, FM_CustomSlotsXp4JournalAppend, 0xebffec73, FM_CustomSlotsXp4JournalAppend, FM_PHASE_MAIN
x70mod_code_record X70MOD_KIND_BL, custom_bank_journal_flush+0xa8, FM_CustomSlotsXp4JournalReadback, 0xebffff50, FM_CustomSlotsXp4JournalReadback, FM_PHASE_MAIN
