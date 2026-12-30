/* The stock FILM SIMULATION BKT plan is three frames: the reccont handle
 * count, the resource choices copied into the frame control, and the plane
 * copy loop that gives each clone the reference sensor plane. */
#include "x70mod.h"
.arm
.text
.balign 4

.global FM_customSettingsBkt_finish_thunk
.type FM_customSettingsBkt_finish_thunk, %function
FM_customSettingsBkt_finish_thunk:
    push {r1-r3, r12, lr}
    sub sp, sp, #4
    mov r0, #3
    bl FM_customSettingsBkt_finish_count
    add sp, sp, #4
    pop {r1-r3, r12, lr}
    b record_finish_capture_category + 0x68
.size FM_customSettingsBkt_finish_thunk, .-FM_customSettingsBkt_finish_thunk
fm_hook_insn record_finish_capture_category + 0x64, FM_customSettingsBkt_finish_thunk, 0xe3a00003

.global FM_customSettingsBkt_plane_thunk
.type FM_customSettingsBkt_plane_thunk, %function
FM_customSettingsBkt_plane_thunk:
    push {r0-r2, r12, lr}
    sub sp, sp, #4
    bl FM_customSettingsBkt_plane_count
    mov r3, r0
    add sp, sp, #4
    pop {r0-r2, r12, lr}
    cmp r8, r3
    b record_current_prepare_capture_operation + 0x1b0
.size FM_customSettingsBkt_plane_thunk, .-FM_customSettingsBkt_plane_thunk
fm_hook_insn record_current_prepare_capture_operation + 0x1ac, FM_customSettingsBkt_plane_thunk, 0xe3580003
