#include "x70mod.h"
#include "camera_state_exr2_target.generated.h"
.syntax unified
.arm
.text

/* All sites replace a store. Save the interrupted volatile registers and flags,
 * perform the store, then report its old and new values on the UI task. */
.macro begin_hook name
.global \name
.type \name, %function
\name:
    push {r0-r3,r12,lr}
    mrs r12, cpsr
    push {r12,lr}
.endm
.macro end_hook name, stock, offset
    pop {r12,lr}
    msr cpsr_f, r12
    pop {r0-r3,r12,lr}
    b \stock+\offset+4
.size \name, .-\name
.endm

/* Some interrupted stock functions have a four-byte-aligned stack. */
.macro call_aligned function
    mov r12, sp
    bic sp, sp, #7
    push {r12,lr}
    bl \function
    pop {r12,lr}
    mov sp, r12
.endm

/* Mode stores use register-indexed word addresses. Three of them are in
 * startup code; they are hooked once main is loaded, because publishing reads
 * record_transition_state, which is main-phase data. Before then a read
 * returns stock's own values at revision 0. */

#if CAMERA_STATE_EXR2_CAMERA_MODE_STORE_COVERAGE
/* The transition hooks below store machine 24 at #0x30 and check X70's
 * instruction words; a body whose machine sits elsewhere takes commit coverage. */
#if CAMERA_STATE_EXR2_CAMERA_RECORD_TRANSITION_OFFSET != 0x30 || !CAMERA_STATE_EXR2_CAMERA_RECORD_TRANSITION
#error "camera_mode_store_coverage 1 needs the X70 machine-24 offset 0x30"
#endif
/* Every other located store; a body with commit coverage hooks the commit only. */
begin_hook FM_CameraStateExr2_modeStore1
    ldr r0, [r3,r2]
    ldr r1, [sp,#8]              @ saved stock r0
    str r1, [r3,r2]
    call_aligned FM_CameraStateExr2_modeStored
end_hook FM_CameraStateExr2_modeStore1, ui_frame_set_field_ce08, 0x14
fm_hook_insn ui_frame_set_field_ce08+0x14, FM_CameraStateExr2_modeStore1, 0xe7830002, FM_PHASE_MAIN


/* Two additional direct stores set the same word during initialization and
 * the top-level recovery path. */
begin_hook FM_CameraStateExr2_modeInitialize
    ldr r0, [r5,r3]
    str r6, [r5,r3]
    mov r1, r6
    call_aligned FM_CameraStateExr2_modeStored
end_hook FM_CameraStateExr2_modeInitialize, ui_initialize_frame_policy_and_categories, 0x248
fm_hook_insn ui_initialize_frame_policy_and_categories+0x248, FM_CameraStateExr2_modeInitialize, 0xe7856003, FM_PHASE_MAIN

begin_hook FM_CameraStateExr2_modeRecovery
    ldr r0, [r3,r2]
    str r1, [r3,r2]
    call_aligned FM_CameraStateExr2_modeStored
end_hook FM_CameraStateExr2_modeRecovery, ui_top_default_state3, 0x1e8
fm_hook_insn ui_top_default_state3+0x1e8, FM_CameraStateExr2_modeRecovery, 0xe7831002

/* Conditional action stores are entered only when EQ holds; the original
 * flags are still live at the replacement branch. */
.macro transition name, stock, offset, source, expected, conditional=0
.global \name
.type \name, %function
\name:
.if \conditional
    bne \stock+\offset+4
.endif
    push {r0-r3,r12,lr}
    mrs r12, cpsr
    push {r12,lr}
    ldrh r0, [r3,#0x30]
.ifc \source,r0
    ldr r1, [sp,#8]
.else
    mov r1, \source
.endif
    strh r1, [r3,#0x30]
    call_aligned FM_CameraStateExr2_transitionStored
    pop {r12,lr}
    msr cpsr_f, r12
    pop {r0-r3,r12,lr}
    b \stock+\offset+4
.size \name, .-\name
fm_hook_insn \stock+\offset, \name, \expected
.endm

transition FM_CameraStateExr2_transitionReset, ui_reset_machine_states, 0x74, r2, 0xe1c323b0
transition FM_CameraStateExr2_transitionA, ui_state_0030_event_0_state_0_00f93b84, 0x80, r2, 0x01c323b0, 1
transition FM_CameraStateExr2_transitionB, ui_state_0030_event_0_state_0_00f93b84, 0x9c, r0, 0x01c303b0, 1
transition FM_CameraStateExr2_transitionC, ui_state_0030_event_0_state_0_00f93b84, 0xb0, r2, 0xe1c323b0
transition FM_CameraStateExr2_transitionD, ui_state_0030_event_0_state_0_00f93b84, 0xf0, r2, 0xe1c323b0
transition FM_CameraStateExr2_transitionE, ui_machine_24_action_14, 0x2c, r0, 0x01c303b0, 1
transition FM_CameraStateExr2_transitionF, ui_machine_24_action_16, 0x2c, r2, 0x01c323b0, 1
transition FM_CameraStateExr2_transitionG, ui_state_0030_event_f_state_3_00f93f40, 0x110, r2, 0x01c323b0, 1
transition FM_CameraStateExr2_transitionH, ui_state_0030_event_f_state_3_00f93f40, 0x124, r2, 0xe1c323b0
transition FM_CameraStateExr2_transitionI, ui_machine_24_action_18, 0x20, r2, 0xe1c323b0

/* The dispatcher writes any machine by index; r5 is the byte offset here. */
begin_hook FM_CameraStateExr2_transitionDispatch
    ldrh r0, [r2,r5]
    strh r3, [r2,r5]
    cmp r5, #0x30
    bne 1f
    mov r1, r3
    call_aligned FM_CameraStateExr2_transitionStored
1:
end_hook FM_CameraStateExr2_transitionDispatch, ui_dispatch_machine_event, 0xec
fm_hook_insn ui_dispatch_machine_event+0xec, FM_CameraStateExr2_transitionDispatch, 0xe18230b5
#endif
