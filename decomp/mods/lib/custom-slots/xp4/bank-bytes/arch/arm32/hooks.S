#include "x70mod.h"
.syntax unified
.arm
/* The custom setting entries (banks.c). Each gate takes over a stock entry; its Stock twin
 * replays the entry's first instruction (a push), the word the hook site checks, and continues at
 * the next word. The saves are two-register entries (push {r11, lr}). The edit page's first word is
 * FM_CUSTOM_SLOTS_EDIT_ENTRY: the X-E4 2.01's push {r4, r5, r11, lr} by default (the X-S10 3.11
 * pushes {r4, r11, lr}). */
#ifndef FM_CUSTOM_SLOTS_EDIT_ENTRY
#define FM_CUSTOM_SLOTS_EDIT_ENTRY 0xe92d4830
#endif
.macro bank_gate symbol, name, instruction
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
    .word \instruction
    ldr pc, =\symbol+4
    .ltorg
.size FM_CustomSlotsXp4\name\()Stock,.-FM_CustomSlotsXp4\name\()Stock
fm_hook_insn \symbol, FM_CustomSlotsXp4\name\()Gate, \instruction, FM_PHASE_MAIN
.endm

/* The save: the live settings (profile 8) into the selected bank. */
bank_gate custom_setting_save, Save, 0xe92d4800
#ifdef FM_CUSTOM_SLOTS_SAVE_ALT
/* A second save route into the same copy (the X-S10's SAVE CURRENT SETTINGS). */
bank_gate custom_setting_save_alt, SaveAlt, 0xe92d4800
#endif
#ifdef XPP_BANK_SELECT_RECALL
/* X-T30 II: the bank is selected in place, not copied to the live profile. */
bank_gate custom_setting_recall, Recall, 0xe92d4830
#else
/* The edit page: the selected bank into the settings the editor works on. */
bank_gate custom_setting_edit_load, Edit, FM_CUSTOM_SLOTS_EDIT_ENTRY
#endif
