#include "x70mod.h"
/* osd_element_shown's result instructions: the X-T20's offsets unless the target header names its own. */
#ifndef XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT
#define XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT 0x4b4
#define XPP_OSD_ELEMENT_SETTING_RESULT 0x4bc
#endif
.syntax unified
.arm

/* Replay each stock result instruction, publish only MF_RANGEFINDER, then
 * branch to the untouched stock epilogue. Returning through that fallthrough
 * closes the audit activity before any caller can perform persistent writes. */
fm_hook_insn osd_element_shown + XPP_OSD_ELEMENT_FORCED_RESULT, FM_FocusXpp_visibilityForcedResult, 0xe5d30000
fm_hook_insn osd_element_shown + XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT, FM_FocusXpp_visibilityNonSnapshotResult, 0xe3a00001
fm_hook_insn osd_element_shown + XPP_OSD_ELEMENT_SETTING_RESULT, FM_FocusXpp_visibilitySettingResult, 0xe1a00006

.macro publish_visibility_result
    push {r0-r3, r12, lr}
    mov r1, r0
    mov r0, r4
    bl FM_FocusXpp_visibilityPublishResult
    pop {r0-r3, r12, lr}
.endm

.section .text.FM_FocusXpp_visibilityForcedResult,"ax",%progbits
.balign 4
.global FM_FocusXpp_visibilityForcedResult
.type FM_FocusXpp_visibilityForcedResult,%function
FM_FocusXpp_visibilityForcedResult:
    ldrb r0, [r3]
    publish_visibility_result
    b osd_element_shown + XPP_OSD_ELEMENT_FORCED_RESULT + 4
.size FM_FocusXpp_visibilityForcedResult,.-FM_FocusXpp_visibilityForcedResult
.ltorg

.section .text.FM_FocusXpp_visibilityNonSnapshotResult,"ax",%progbits
.balign 4
.global FM_FocusXpp_visibilityNonSnapshotResult
.type FM_FocusXpp_visibilityNonSnapshotResult,%function
FM_FocusXpp_visibilityNonSnapshotResult:
    mov r0, #1
    publish_visibility_result
    b osd_element_shown + XPP_OSD_ELEMENT_NON_SNAPSHOT_RESULT + 4
.size FM_FocusXpp_visibilityNonSnapshotResult,.-FM_FocusXpp_visibilityNonSnapshotResult
.ltorg

.section .text.FM_FocusXpp_visibilitySettingResult,"ax",%progbits
.balign 4
.global FM_FocusXpp_visibilitySettingResult
.type FM_FocusXpp_visibilitySettingResult,%function
FM_FocusXpp_visibilitySettingResult:
    mov r0, r6
    publish_visibility_result
    b osd_element_shown + XPP_OSD_ELEMENT_SETTING_RESULT + 4
.size FM_FocusXpp_visibilitySettingResult,.-FM_FocusXpp_visibilitySettingResult
.ltorg
