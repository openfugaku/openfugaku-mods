#include "x70mod.h"
#include "playback.h"

.text
.balign 4

fm_hook_insn XE5_PLAYBACK_DISPATCH, FM_PlaybackButtons_dispatch, XE5_PLAYBACK_DISPATCH_WORD

.global FM_PlaybackButtons_stockDispatch
FM_PlaybackButtons_stockDispatch:
    stp x29, x30, [sp, #-0x20]!
    ldr x16, =XE5_PLAYBACK_DISPATCH + 4
    br x16

/* Stock reaches this call only while the short-press timer is active. */
fm_hook_insn XE5_PLAYBACK_RELEASE_CANCEL_SITE, FM_PlaybackButtons_releaseThunk, XE5_PLAYBACK_RELEASE_CANCEL_WORD
FM_PlaybackButtons_releaseThunk:
    bl FM_PlaybackButtons_release
    ldr x16, =XE5_PLAYBACK_RELEASE_RETURN
    br x16

.global FM_PlaybackButtons_cancelTimer
FM_PlaybackButtons_cancelTimer:
    ldr x16, =XE5_PLAYBACK_CANCEL_TIMER
    br x16

/* The default-setting path branches away before the patched load. Only
 * substitute the live bank-0 byte, preserving stock's common epilogue. */
fm_hook_insn XE5_PLAYBACK_FN_READ_SITE, FM_PlaybackButtons_readThunk, XE5_PLAYBACK_FN_READ_WORD
FM_PlaybackButtons_readThunk:
    cbnz w21, 1f
    adrp x16, FM_PlaybackButtons_override
    add x16, x16, :lo12:FM_PlaybackButtons_override
    ldar w19, [x16]
    cbz w19, 1f
    sub w19, w19, #1
    b 2f
1:
    ldrb w19, [x0, #0xa04]
2:
    ldr x16, =XE5_PLAYBACK_FN_READ_SITE + 4
    br x16

fm_hook_insn XE5_PLAYBACK_TRANSLATE, FM_PlaybackButtons_map, XE5_PLAYBACK_TRANSLATE_WORD

.global FM_PlaybackButtons_stockMap
FM_PlaybackButtons_stockMap:
    mov w4, #0x105a
    ldr x16, =XE5_PLAYBACK_TRANSLATE + 4
    br x16

/* Category 10, key 0x116 dispatches here through the stock availability
 * switch. Keep the rest of that case and its common exit in stock. */
fm_hook_insn XE5_PLAYBACK_INSTAX_AUTO_READ_SITE, FM_PlaybackButtons_instaxAutoRead, XE5_PLAYBACK_INSTAX_AUTO_READ_WORD
FM_PlaybackButtons_instaxAutoRead:
    bl FM_PlaybackButtons_instaxRowMode
    ldr x16, =XE5_PLAYBACK_INSTAX_AUTO_READ_SITE + 4
    br x16
