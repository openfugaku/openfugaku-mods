#include "x70mod.h"
#include "custom_slots_xp4_copy_slot_target.generated.h"
.syntax unified
.arm
/* The custom-setting operations of a body whose copy names the bank (banks.c).
 * Each gate takes over a stock entry; its Stock twin replays the entry's first instruction, which the
 * hook site checks, and continues at the next word. */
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

/* The entry words are push {r11,lr} for both saves and push {r4,r5,r11,lr} for recall and edit-load
 * (X-T4 2.12, X-Pro3 2.00). The copy's entry differs by body (the X-T4 2.12 saves r4-r8, the X-Pro3
 * 2.00 r4-r7), so it is the target's custom_profile_copy_entry; the Stock twin replays that word. */
bank_gate custom_setting_save, Save, 0xe92d4800, r11,lr
/* The menu's SAVE CURRENT SETTINGS runs this second entry (dispatcher operation 0x1b), not the one
 * above (operation 0x5f): the same copy, without a second call. */
bank_gate custom_setting_save_alt, SaveAlt, 0xe92d4800, r11,lr
bank_gate custom_setting_recall, Recall, 0xe92d4830, r4,r5,r11,lr
bank_gate custom_setting_edit_load, Edit, 0xe92d4830, r4,r5,r11,lr

.section .text.FM_CustomSlotsXp4CopyGate,"ax",%progbits
.global FM_CustomSlotsXp4CopyGate
.type FM_CustomSlotsXp4CopyGate,%function
FM_CustomSlotsXp4CopyGate:
    ldr r12, =FM_CustomSlotsXp4CopyHook   /* a B to a Thumb hook needs a linker stub, which mod regions refuse */
    bx r12
    .ltorg
.size FM_CustomSlotsXp4CopyGate,.-FM_CustomSlotsXp4CopyGate

.section .text.FM_CustomSlotsXp4CopyStock,"ax",%progbits
.global FM_CustomSlotsXp4CopyStock
.type FM_CustomSlotsXp4CopyStock,%function
FM_CustomSlotsXp4CopyStock:
    .word CUSTOM_SLOTS_XP4_COPY_SLOT_CUSTOM_PROFILE_COPY_ENTRY
    ldr pc, =custom_profile_copy+4
    .ltorg
.size FM_CustomSlotsXp4CopyStock,.-FM_CustomSlotsXp4CopyStock
/* A target may install this entry at startup (CUSTOM_SLOTS_XP4_COPY_AT_STARTUP): on the X-Pro3 2.00 the main-phase
 * patch at custom_profile_copy never took (emulator 2026-12-15: the word stayed 0xe92d48f0 while the other main-phase
 * sites were patched), so no save moment opened and C1-C7 extras were never stored. */
#ifdef CUSTOM_SLOTS_XP4_COPY_AT_STARTUP
fm_hook_insn custom_profile_copy, FM_CustomSlotsXp4CopyGate, CUSTOM_SLOTS_XP4_COPY_SLOT_CUSTOM_PROFILE_COPY_ENTRY, FM_PHASE_STARTUP
#else
fm_hook_insn custom_profile_copy, FM_CustomSlotsXp4CopyGate, CUSTOM_SLOTS_XP4_COPY_SLOT_CUSTOM_PROFILE_COPY_ENTRY, FM_PHASE_MAIN
#endif
