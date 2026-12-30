/* Panel mirror thunks: register-exact entries from stock code into the C hook
 * bodies in hdmi_rec.c. Port of patch_record_format, patch_movdc_start,
 * patch_movdc_start3/4 and patch_cold_start.
 *
 * Each thunk saves r0-r3, r12 and lr (six words, so an 8-byte aligned stack
 * stays aligned) around the AAPCS call, then reproduces the replaced
 * instruction and resumes after the hooked site.
 *
 * The expected words of the fm_hook_insn records are A32 instruction
 * encodings; mod.py checks them against the stock bytes. */
#include "x70mod.h"
#include "hdmi_rec_abi.generated.h"

    .syntax unified
    .arm
    .text

/* ------------------------------------------------------------ REC builder
 * record_build_display_config+0x128 is the switch default `b +0x184` (UI
 * format outside 0xd3..0xda: keep the current driver format). r3 = UI format
 * - 0xd3, r4 = output configuration, r6 = REC display mode. Mapped: r3 = the
 * driver format and continue at the join +0x198 (`str r3,[r4,#0x14]`);
 * otherwise the original default. Code after either target sets the flags
 * before it reads them, so the thunk's compare is not visible. */
    fm_hook_b record_build_display_config+0x128, hdmi_rec_format_thunk

    .global hdmi_rec_format_thunk
    .type hdmi_rec_format_thunk, %function
hdmi_rec_format_thunk:
    push {r0-r3, r12, lr}
    mov r0, r3
    mov r1, r4
    mov r2, r6
    bl hdmi_rec_record_format
    cmp r0, #0
    strge r0, [sp, #12]                 @ mapped: the new r3
    pop {r0-r3, r12, lr}                @ flags survive the pop
    bge record_build_display_config+FUJIMOD_HDMI_REC_RECORD_FORMAT_MAPPED_RESUME_OFFSET
    b record_build_display_config+FUJIMOD_HDMI_REC_RECORD_FORMAT_DEFAULT_RESUME_OFFSET
    .size hdmi_rec_format_thunk, . - hdmi_rec_format_thunk

/* ------------------------------------------------------------ MOVDC starts
 * The MOVDC start handlers are
 * operation_start_through_4002 (message 0x4002),
 * operation_start_preview_stage_4003 (0x4003) and
 * operation_start_extended_stage_4004 (0x4004).
 * Each site is the panel compare before `cmpne r3,#3; bne <start>`; r3 =
 * start panel, r2 = 0 where the compare is `cmp r3,r2`. Accepted: `cmp r3,#0x7f`
 * gives NE for panel 0 (the stock cmpne then also sees NE: start). Otherwise
 * the original compare. Every register is preserved; only the flags differ,
 * and only when accepted. */
    fm_hook_insn operation_start_through_4002+0x288, hdmi_rec_movdc_thunk, 0xe1530002     @ cmp r3,r2

    .global hdmi_rec_movdc_thunk
    .type hdmi_rec_movdc_thunk, %function
hdmi_rec_movdc_thunk:
    push {r0-r3, r12, lr}
    mov r0, r3
    bl hdmi_rec_movdc_start
    cmp r0, #1
    pop {r0-r3, r12, lr}
    bne 1f
    cmp r3, #0x7f                       @ accepted: panel 0 compares NE
    b operation_start_through_4002+FUJIMOD_HDMI_REC_THROUGH_4002_RESUME_OFFSET
1:  cmp r3, r2                          @ original instruction
    b operation_start_through_4002+FUJIMOD_HDMI_REC_THROUGH_4002_RESUME_OFFSET
    .size hdmi_rec_movdc_thunk, . - hdmi_rec_movdc_thunk

    fm_hook_insn operation_start_preview_stage_4003+0x1c0, hdmi_rec_movdc4003_thunk, 0xe3530000 @ cmp r3,#0

    .global hdmi_rec_movdc4003_thunk
    .type hdmi_rec_movdc4003_thunk, %function
hdmi_rec_movdc4003_thunk:
    push {r0-r3, r12, lr}
    mov r0, r3
    bl hdmi_rec_movdc_start_4003
    cmp r0, #1
    pop {r0-r3, r12, lr}
    bne 1f
    cmp r3, #0x7f
    b operation_start_preview_stage_4003+FUJIMOD_HDMI_REC_PREVIEW_4003_RESUME_OFFSET
1:  cmp r3, #0                          @ original instruction
    b operation_start_preview_stage_4003+FUJIMOD_HDMI_REC_PREVIEW_4003_RESUME_OFFSET
    .size hdmi_rec_movdc4003_thunk, . - hdmi_rec_movdc4003_thunk

    fm_hook_insn operation_start_extended_stage_4004+0x21c, hdmi_rec_movdc4004_thunk, 0xe1530002 @ cmp r3,r2

    .global hdmi_rec_movdc4004_thunk
    .type hdmi_rec_movdc4004_thunk, %function
hdmi_rec_movdc4004_thunk:
    push {r0-r3, r12, lr}
    mov r0, r3
    bl hdmi_rec_movdc_start_4004
    cmp r0, #1
    pop {r0-r3, r12, lr}
    bne 1f
    cmp r3, #0x7f
    b operation_start_extended_stage_4004+FUJIMOD_HDMI_REC_EXTENDED_4004_RESUME_OFFSET
1:  cmp r3, r2                          @ original instruction
    b operation_start_extended_stage_4004+FUJIMOD_HDMI_REC_EXTENDED_4004_RESUME_OFFSET
    .size hdmi_rec_movdc4004_thunk, . - hdmi_rec_movdc4004_thunk

/* ------------------------------------------------------------ SACLAC cold restart
 * s54_configure_auxiliary_profile_mode+0x124 (SACLAC through start) is
 * `ldr r1,[r4,#0xc]`: r4 = start request copy, word +0xc its warm/cold
 * value. The C body may clear that word; the thunk then executes the original
 * load. All other registers and the flags are preserved. */
    fm_hook_insn s54_configure_auxiliary_profile_mode+0x124, hdmi_rec_cold_thunk, 0xe594100c @ ldr r1,[r4,#0xc]

    .global hdmi_rec_cold_thunk
    .type hdmi_rec_cold_thunk, %function
hdmi_rec_cold_thunk:
    push {r0-r3, r12, lr}
    mrs r12, apsr
    push {r4, r12}                      @ flags (r4 only keeps the stack 8-aligned)
    mov r0, r4
    bl hdmi_rec_cold_start
    pop {r4, r12}
    msr apsr_nzcvq, r12
    pop {r0-r3, r12, lr}
    ldr r1, [r4, #0xc]                  @ original instruction
    b s54_configure_auxiliary_profile_mode+FUJIMOD_HDMI_REC_SACLAC_COLD_RESUME_OFFSET
    .size hdmi_rec_cold_thunk, . - hdmi_rec_cold_thunk
