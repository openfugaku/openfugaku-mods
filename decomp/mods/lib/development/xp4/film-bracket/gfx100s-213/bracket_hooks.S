/* GFX100S 2.13: verified single-instruction thunks for lib/development/xp4/film-bracket.
 *
 * Each thunk preserves caller registers, aligns sp to 8 bytes around the C call, and resumes
 * at the next instruction (or stock branch target) via ldr pc, =symbol. All stock instruction
 * words are checked against GXUP0004.DAT in tests/test_gfx100s_bracket_sites.py. */
#include "x70mod.h"
.syntax unified
.arm
.text

/* 0x022723cc (0x022721f8): replaces `mov r4, #3` (0xe3a04003).
 * r2 holds live settings; [r2, #4] is drive mode (6 = FILM SIMULATION BKT). */
.global FM_Development_bracketShotCountThunk
.type FM_Development_bracketShotCountThunk, %function
FM_Development_bracketShotCountThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    ldrb r0, [r2, #4]
    bl FM_Development_bracketShotCount
    mov r4, r0
    pop {r0-r3, r12, lr}
    mov sp, r12
    ldr pc, =reccf_bkt_shot_count_site + 4
.size FM_Development_bracketShotCountThunk, .-FM_Development_bracketShotCountThunk
fm_hook_insn reccf_bkt_shot_count_site, FM_Development_bracketShotCountThunk, 0xe3a04003

/* 0x0226ca04 (0x0226c9d4): replaces `mov r0, #3` (0xe3a00003) before `ldmia sp!, {r11, pc}`.
 * r0 holds sub_kind (0 for FILM SIMULATION BKT, 1..3 for DR/ISO/WB BKT). */
.global FM_Development_bracketRfrCountThunk
.type FM_Development_bracketRfrCountThunk, %function
FM_Development_bracketRfrCountThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r1-r3, r12, lr}
    bl FM_Development_bracketRfrCount
    pop {r1-r3, r12, lr}
    mov sp, r12
    ldr pc, =reccf_bkt_rfr_count_site + 4
.size FM_Development_bracketRfrCountThunk, .-FM_Development_bracketRfrCountThunk
fm_hook_insn reccf_bkt_rfr_count_site, FM_Development_bracketRfrCountThunk, 0xe3a00003

/* 0x022d8224 (0x022d8058): replaces `str r0, [r1, #0x3f4]` (0xe58103f4).
 * r2 = req (with drive at +0x8c8 and raw_mode at +0x906 already copied by 0x012ce4e8),
 * r1 = req + 0x5000, r0 = RNum (0x038e7224), r3 = 0x038e6d20 where [r3 + 0xa728] is
 * 0x038f1448 (pre-increment CNum: 0 exclusively on Frame 1 of each new shot). */
.global FM_Development_bracketBindShotThunk
.type FM_Development_bracketBindShotThunk, %function
FM_Development_bracketBindShotThunk:
    str r0, [r1, #0x3f4]
    add r12, r3, #0xa000
    ldr r12, [r12, #0x728]
    cmp r12, #0
    ldrne pc, =reccf_rnum_assign_site + 4
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r1, r0
    mov r0, r2
    bl FM_Development_bracketBindShot
    pop {r0-r3, r12, lr}
    mov sp, r12
    ldr pc, =reccf_rnum_assign_site + 4
.size FM_Development_bracketBindShotThunk, .-FM_Development_bracketBindShotThunk
fm_hook_insn reccf_rnum_assign_site, FM_Development_bracketBindShotThunk, 0xe58103f4

/* 0x02313e88 (0x02313d20): replaces `ldrb r3, [r4, #0x936]` (0xe5d43936).
 * r4 holds the Frame 1 request buffer (r4+0x8c8 == drive 6, r4+0x53f4 == RNum).
 * When this shot's snapshot has Custom Settings BKT active, branch to live Film Sim read (0x02314318). */
.global FM_Development_bracketFrame1FilmThunk
.type FM_Development_bracketFrame1FilmThunk, %function
FM_Development_bracketFrame1FilmThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r0, r4
    bl FM_Development_bracketFrame1FilmCheck
    cmp r0, #0
    pop {r0-r3, r12, lr}
    mov sp, r12
    ldrne pc, =reccf_frame1_live_film_path
    ldrb r3, [r4, #0x936]
    ldr pc, =reccf_frame1_film_site + 4
.size FM_Development_bracketFrame1FilmThunk, .-FM_Development_bracketFrame1FilmThunk
fm_hook_insn reccf_frame1_film_site, FM_Development_bracketFrame1FilmThunk, 0xe5d43936

/* 0x022d89e0 (0x022d8058): replaces `ldr r2, [r3, #4]` (0xe5932004).
 * r0 = frame clone index. Indices 0..2 use pre-allocated 0x039954ec[r0]; index 3+
 * allocates and clones a fresh handle from the 129-handle pool. */
.global FM_Development_bracketCloneHandleThunk
.type FM_Development_bracketCloneHandleThunk, %function
FM_Development_bracketCloneHandleThunk:
    cmp r0, #3
    ldrcc r2, [r3, #4]
    ldrcc pc, =reccf_clone_handle_load_site + 4
    mov r12, sp
    bic sp, sp, #7
    push {r0, r1, r3, r4, r12, lr}
    bl FM_Development_bracketAllocExtraHandle
    mov r2, r0
    pop {r0, r1, r3, r4, r12, lr}
    mov sp, r12
    ldr pc, =reccf_clone_handle_load_site + 4
.size FM_Development_bracketCloneHandleThunk, .-FM_Development_bracketCloneHandleThunk
fm_hook_insn reccf_clone_handle_load_site, FM_Development_bracketCloneHandleThunk, 0xe5932004

/* 0x022ef950 (0x022ef648): replaces `cmp r5, #3` (0xe3550003) in 0xcb/0xcd RAW-info broadcast loop.
 * r7 = Frame 1 slot, r5 = incremented sibling index. Uses dynamic RNum sibling count. */
.global FM_Development_bracketRawInfoLoopThunk
.type FM_Development_bracketRawInfoLoopThunk, %function
FM_Development_bracketRawInfoLoopThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r0, r7
    mov r1, r5
    bl FM_Development_bracketRawInfoLoopBound
    cmp r5, r0
    pop {r0-r3, r12, lr}
    mov sp, r12
    ldrcs pc, =reccf_raw_info_loop_done
    ldr pc, =reccf_raw_info_loop_next
.size FM_Development_bracketRawInfoLoopThunk, .-FM_Development_bracketRawInfoLoopThunk
fm_hook_insn reccf_raw_info_loop_site, FM_Development_bracketRawInfoLoopThunk, 0xe3550003

/* 0x022f02d4 (0x022f0170): replaces `cmp r8, #3` (0xe3580003) in 0xcf RECC-done broadcast loop.
 * r4 = last frame slot, r8 = incremented sibling index. Uses dynamic RNum sibling count. */
.global FM_Development_bracketReccDoneLoopThunk
.type FM_Development_bracketReccDoneLoopThunk, %function
FM_Development_bracketReccDoneLoopThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0-r3, r12, lr}
    mov r0, r4
    mov r1, r8
    bl FM_Development_bracketReccDoneLoopBound
    cmp r8, r0
    pop {r0-r3, r12, lr}
    mov sp, r12
    ldrcs pc, =reccf_recc_done_loop_exit
    ldr pc, =reccf_recc_done_loop_next
.size FM_Development_bracketReccDoneLoopThunk, .-FM_Development_bracketReccDoneLoopThunk
fm_hook_insn reccf_recc_done_loop_site, FM_Development_bracketReccDoneLoopThunk, 0xe3580003

/* 0x022c90a4 (0x022c9048): replaces `mov r0, #1` (0xe3a00001) before `pop {r4, r5, fp, pc}`.
 * r5 holds req. Returns 0 when FILM SIMULATION BKT collapses to 1 frame (RAW ONLY or C1+only-C1)
 * while keeping req[REQ_DRIVE] == 6 intact. */
.global FM_Development_bracketSingleRawBktThunk
.type FM_Development_bracketSingleRawBktThunk, %function
FM_Development_bracketSingleRawBktThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r1-r3, r12, lr}
    mov r0, r5
    bl FM_Development_bracketIsSingleRawBkt
    pop {r1-r3, r12, lr}
    mov sp, r12
    ldr pc, =reccf_single_raw_bkt_site + 4
.size FM_Development_bracketSingleRawBktThunk, .-FM_Development_bracketSingleRawBktThunk
fm_hook_insn reccf_single_raw_bkt_site, FM_Development_bracketSingleRawBktThunk, 0xe3a00001

/* 0x0229972c / 0x02299800 / 0x0229999c (0x0229951c): replace `ldrb r3, [r4, #0x906]` (0xe5d43906).
 * Reports raw_mode=0 for cloned frames (CNum >= 2) in RAW+JPEG Custom Settings BKT whose duplicate
 * .RAF write was skipped so JPEG writes as a standalone JPEG without mutating req[0x906]. */
.global FM_Development_bracketJpgPreModeThunk
.type FM_Development_bracketJpgPreModeThunk, %function
FM_Development_bracketJpgPreModeThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0, r1, r2, r4, r12, lr}
    mov r0, r4
    bl FM_Development_bracketJpgRawMode
    mov r3, r0
    pop {r0, r1, r2, r4, r12, lr}
    mov sp, r12
    ldr pc, =reccf_jpg_pre_mode_site + 4
.size FM_Development_bracketJpgPreModeThunk, .-FM_Development_bracketJpgPreModeThunk
fm_hook_insn reccf_jpg_pre_mode_site, FM_Development_bracketJpgPreModeThunk, 0xe5d43906

.global FM_Development_bracketJpgPostModeThunk
.type FM_Development_bracketJpgPostModeThunk, %function
FM_Development_bracketJpgPostModeThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0, r1, r2, r4, r12, lr}
    mov r0, r4
    bl FM_Development_bracketJpgRawMode
    mov r3, r0
    pop {r0, r1, r2, r4, r12, lr}
    mov sp, r12
    ldr pc, =reccf_jpg_post_mode_site + 4
.size FM_Development_bracketJpgPostModeThunk, .-FM_Development_bracketJpgPostModeThunk
fm_hook_insn reccf_jpg_post_mode_site, FM_Development_bracketJpgPostModeThunk, 0xe5d43906

.global FM_Development_bracketJpgNameModeThunk
.type FM_Development_bracketJpgNameModeThunk, %function
FM_Development_bracketJpgNameModeThunk:
    mov r12, sp
    bic sp, sp, #7
    push {r0, r1, r2, r4, r12, lr}
    mov r0, r4
    bl FM_Development_bracketJpgRawMode
    mov r3, r0
    pop {r0, r1, r2, r4, r12, lr}
    mov sp, r12
    ldr pc, =reccf_jpg_name_mode_site + 4
.size FM_Development_bracketJpgNameModeThunk, .-FM_Development_bracketJpgNameModeThunk
fm_hook_insn reccf_jpg_name_mode_site, FM_Development_bracketJpgNameModeThunk, 0xe5d43906
