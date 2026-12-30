#include "x70mod.h"
#include "highlight_gen.h"
.syntax unified
.arm
/* Playback importer: EXIF MeteringMode (source+0x2ec) is normalized into
 * FRAME_MET at decoded+0xf4, then published unchanged to the session's metering field.
 * The new FRAME_MET value 5 belongs only to the mod; stock values retain
 * their switch. Other manufacturers/models retain the stock unknown value. */
.section .text.highlight_playback_decode_thunk,"ax"
.global highlight_playback_decode_thunk
.type highlight_playback_decode_thunk,%function
highlight_playback_decode_thunk:
    ldrh r3, [r7, r3]
    cmp r3, #255
#if HIGHLIGHT_HAS_RAW_HIGHLIGHT
    beq highlight_playback_source
    cmp r3, #254
highlight_playback_source:
#endif
    bne playback_decode_exif_metadata + 0x4c4
    push {r0-r3, ip, lr}
    mov r0, r7
    bl highlight_is_own_source
    cmp r0, #1
    pop {r0-r3, ip, lr}
    bne playback_decode_exif_metadata + 0x4c4
#if HIGHLIGHT_HAS_RAW_HIGHLIGHT
    cmp r3, #254
    moveq r3, #6
    movne r3, #5
#else
    mov r3, #5
#endif
    str r3, [r8, #0xf4]
    b playback_decode_exif_metadata + 0x520
.size highlight_playback_decode_thunk, .-highlight_playback_decode_thunk
fm_hook_insn playback_decode_exif_metadata + 0x4c0, highlight_playback_decode_thunk, 0xe19730b3
