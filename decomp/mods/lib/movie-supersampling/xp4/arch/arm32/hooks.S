/* The sites of supersampling.c whose first instruction FM_HOOK_ENTRY_ARGS does not replay. */
#include "fm_hook.h"
    .syntax unified
    .arm
    .text

    /* Inside setp_effective_get, where r2 is the state's movie size and only r0 to r3 are in use: the size with rate and
     * bitrate, and MOVIE MODE. The handler gets r0 to r3 as FM_HOOK_ENTRY_ARGS passes them. */
    .macro read_size_site site
    fm_hook_insn \site, \site\()_thunk, 0xe54b2029
    .type \site\()_thunk, %function
\site\()_thunk:
    push {r0-r3}
    push {r4, lr}
    add r0, sp, #8
    mov r4, sp
    bic sp, sp, #7
    bl FM_MovieSupersamplingXp4_readSize
    mov sp, r4
    pop {r4, lr}
    pop {r0-r3}
    strb r2, [fp, #-0x29]
    ldr pc, =\site + 4
    .ltorg
    .size \site\()_thunk, . - \site\()_thunk
    .endm

    read_size_site setp_effective_movie_size_rate
    read_size_site setp_effective_movie_size_mode

    /* The screen overlay, before it picks the sign under the card symbol: a function of no arguments that starts with the
     * two instructions repeated here. */
    fm_hook_long_branch shooting_overlay_signs, shooting_overlay_signs_thunk, 0xe92d4830, 0xe28db00c
    .type shooting_overlay_signs_thunk, %function
shooting_overlay_signs_thunk:
    push {r4, r5, fp, lr}
    add fp, sp, #0xc
    bl FM_MovieSupersamplingXp4_drawSigns
    ldr pc, =shooting_overlay_signs + 8
    .ltorg
    .size shooting_overlay_signs_thunk, . - shooting_overlay_signs_thunk
