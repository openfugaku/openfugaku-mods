/* X70 1.10. The two intervening stock wrappers each push {r11,lr}.
 * These are the returns immediately after their checked BL instructions. */
#include "x70mod.h"
.syntax unified
.arm
.section .rodata.FM_CustomSlotsExr2OriginSites,"a",%progbits
.balign 4
.global FM_CustomSlotsExr2OriginSites
FM_CustomSlotsExr2OriginSites:
    .word ui_backup_copy_profile_settings_forward + 12
    .word ui_copy_record_profile_settings + 12
    .word ui_apply_record_profile_mode + 0x58
    .word ui_caller_01080d78_helper_2 + 0x28
    .word ui_restore_current_record_profile + 0x48
    .word ui_caller_01080d78_helper_1 + 0x28
    .word ui_machine_39_action_7_helper_0 + 0x44

.section .text.FM_CustomSlotsExr2StockReady,"ax",%progbits
.type FM_CustomSlotsExr2StockReady,%function
FM_CustomSlotsExr2StockReady:
    push {r4,lr}
    bl ui_caller_0107f668_helper_3
    mov r0,#0
    bl FM_CustomSlotsExr2RecallReady
    pop {r4,pc}
.size FM_CustomSlotsExr2StockReady,.-FM_CustomSlotsExr2StockReady
fm_hook_call ui_apply_record_profile_mode, ui_caller_0107f668_helper_3, 1, FM_CustomSlotsExr2StockReady, FM_PHASE_MAIN
