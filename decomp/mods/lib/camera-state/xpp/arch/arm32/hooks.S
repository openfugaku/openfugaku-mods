#include "x70mod.h"
.syntax unified
.arm
.text

/* Stock stores stay in stock text. Preserve all interrupted volatile registers
 * and flags; callers can have a four-byte-aligned stack. Only C decides whether
 * this is a normal-mode UI-task observation. */
.macro observe_body
    push {r0-r3,r12,lr}
    mrs r12, cpsr
    push {r12,lr}
    mov r12, sp
    bic sp, sp, #7
    push {r12,lr}
    bl FM_CameraStateXpp_stored
    pop {r12,lr}
    mov sp, r12
    pop {r12,lr}
    msr cpsr_f, r12
    pop {r0-r3,r12,lr}
.endm

.macro observe name
.global \name
.type \name, %function
\name:
    observe_body
.endm

.macro post name, site, word, resume=1
observe \name
    .word \word
.if \resume
    b \site+4
.endif
.size \name, .-\name
fm_hook_insn \site, \name, \word
.endm

#ifdef FM_CAMERA_MODE_SET_STORE
/* The setter ends at the pop. Start one word earlier so the next
 * function's entry stays intact. Replay the store before observing. */
.global FM_CameraStateXpp_mode_set
.type FM_CameraStateXpp_mode_set, %function
FM_CameraStateXpp_mode_set:
    .word FM_CAMERA_MODE_SET_STORE
    observe_body
    .word FM_CAMERA_MODE_SET_WORD
.size FM_CameraStateXpp_mode_set, .-FM_CameraStateXpp_mode_set
fm_hook_long_branch ui_camera_mode_set_after_store-4, FM_CameraStateXpp_mode_set, FM_CAMERA_MODE_SET_STORE, FM_CAMERA_MODE_SET_WORD

.macro post_far name, site, word, nextword
observe \name
    .word \word
    .word \nextword
    ldr pc, =\site+8
.size \name, .-\name
fm_hook_long_branch \site, \name, \word, \nextword
.endm
post_far FM_CameraStateXpp_mode_commit, ui_camera_mode_commit_after_store, FM_CAMERA_MODE_COMMIT_WORD, FM_CAMERA_MODE_COMMIT_NEXT
post_far FM_CameraStateXpp_mode_initialize, ui_camera_mode_initialize_after_store, FM_CAMERA_MODE_INITIALIZE_WORD, FM_CAMERA_MODE_INITIALIZE_NEXT
#else
post FM_CameraStateXpp_mode_set, ui_camera_mode_set_after_store, FM_CAMERA_MODE_SET_WORD, 0
post FM_CameraStateXpp_mode_commit, ui_camera_mode_commit_after_store, FM_CAMERA_MODE_COMMIT_WORD, 1
post FM_CameraStateXpp_mode_initialize, ui_camera_mode_initialize_after_store, FM_CAMERA_MODE_INITIALIZE_WORD, 1
#endif
post FM_CameraStateXpp_mode_recovery, ui_camera_mode_recovery_after_store, FM_CAMERA_MODE_RECOVERY_WORD, 1
post FM_CameraStateXpp_transition_reset, ui_camera_transition_reset_after_store, FM_CAMERA_TRANSITION_RESET_WORD, 0
/* A displaced instruction fact enrolls the corresponding native action. */
#ifdef FM_CAMERA_TRANSITION_ACTION_0_WORD
post FM_CameraStateXpp_transition_action_0, ui_camera_transition_action_0_after_store, FM_CAMERA_TRANSITION_ACTION_0_WORD, 0
#endif
#ifdef FM_CAMERA_TRANSITION_ACTION_1_WORD
post FM_CameraStateXpp_transition_action_1, ui_camera_transition_action_1_after_store, FM_CAMERA_TRANSITION_ACTION_1_WORD, 0
#endif
#ifdef FM_CAMERA_TRANSITION_ACTION_2_WORD
post FM_CameraStateXpp_transition_action_2, ui_camera_transition_action_2_after_store, FM_CAMERA_TRANSITION_ACTION_2_WORD, 0
#endif
#ifdef FM_CAMERA_TRANSITION_ACTION_3_WORD
post FM_CameraStateXpp_transition_action_3, ui_camera_transition_action_3_after_store, FM_CAMERA_TRANSITION_ACTION_3_WORD, 0
#endif
#ifdef FM_CAMERA_TRANSITION_ACTION_4_WORD
post FM_CameraStateXpp_transition_action_4, ui_camera_transition_action_4_after_store, FM_CAMERA_TRANSITION_ACTION_4_WORD, 0
#endif
post FM_CameraStateXpp_transition_prepare, ui_camera_transition_prepare_after_store, FM_CAMERA_TRANSITION_PREPARE_WORD, 1
post FM_CameraStateXpp_transition_prepare_alt, ui_camera_transition_prepare_alt_after_store, FM_CAMERA_TRANSITION_PREPARE_ALT_WORD, 1
#ifdef FM_CAMERA_TRANSITION_ACTION_14_WORD
post FM_CameraStateXpp_transition_action_14, ui_camera_transition_action_14_after_store, FM_CAMERA_TRANSITION_ACTION_14_WORD, 0
#endif
#ifdef FM_CAMERA_TRANSITION_ACTION_16_WORD
post FM_CameraStateXpp_transition_action_16, ui_camera_transition_action_16_after_store, FM_CAMERA_TRANSITION_ACTION_16_WORD, 0
#endif
#ifdef FM_CAMERA_TRANSITION_ACTION_17_WORD
post FM_CameraStateXpp_transition_action_17, ui_camera_transition_action_17_after_store, FM_CAMERA_TRANSITION_ACTION_17_WORD, 0
#endif

#ifdef FM_CAMERA_TRANSITION_ACTION_18_BRANCH_WORD
observe FM_CameraStateXpp_transition_action_18_branch
    b ui_camera_transition_resume
.size FM_CameraStateXpp_transition_action_18_branch, .-FM_CameraStateXpp_transition_action_18_branch
fm_hook_insn ui_camera_transition_action_18_branch_after_store, FM_CameraStateXpp_transition_action_18_branch, FM_CAMERA_TRANSITION_ACTION_18_BRANCH_WORD
#endif

#ifdef FM_CAMERA_TRANSITION_ACTION_18_CALL_WORD
observe FM_CameraStateXpp_transition_action_18_call
    ldr lr, =ui_camera_transition_action_18_call_after_store+4
    b ui_camera_transition_follow
.size FM_CameraStateXpp_transition_action_18_call, .-FM_CameraStateXpp_transition_action_18_call
fm_hook_insn ui_camera_transition_action_18_call_after_store, FM_CameraStateXpp_transition_action_18_call, FM_CAMERA_TRANSITION_ACTION_18_CALL_WORD
#endif

#ifdef FM_CAMERA_TRANSITION_ACTION_19_CALL_WORD
observe FM_CameraStateXpp_transition_action_19_call
    ldr lr, =ui_camera_transition_action_19_call_after_store+4
    b ui_camera_transition_follow
.size FM_CameraStateXpp_transition_action_19_call, .-FM_CameraStateXpp_transition_action_19_call
fm_hook_insn ui_camera_transition_action_19_call_after_store, FM_CameraStateXpp_transition_action_19_call, FM_CAMERA_TRANSITION_ACTION_19_CALL_WORD
#endif

.global FM_CameraStateXpp_transition_dispatch
.type FM_CameraStateXpp_transition_dispatch, %function
FM_CameraStateXpp_transition_dispatch:
    push {r12,lr}
    mrs r12, cpsr
    cmp r4, #0x30
    bne 1f
    msr cpsr_f, r12
    pop {r12,lr}
    observe_body
    mov r0, r5
    b ui_camera_transition_dispatch_after_store+4
1:  msr cpsr_f, r12
    pop {r12,lr}
    mov r0, r5
    b ui_camera_transition_dispatch_after_store+4
.size FM_CameraStateXpp_transition_dispatch, .-FM_CameraStateXpp_transition_dispatch
fm_hook_insn ui_camera_transition_dispatch_after_store, FM_CameraStateXpp_transition_dispatch, FM_CAMERA_TRANSITION_DISPATCH_WORD
