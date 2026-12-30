/* The sites of movie_view.c. All are inside a function. */
#include "fm_hook.h"
    .syntax unified
    .arm
    .text

    /* The columns the preview leaves out for its margin. lr is saved on the stack there. */
    fm_hook_insn lv_margin_columns_call, lv_margin_columns_thunk, 0xe730f013
    .type lv_margin_columns_thunk, %function
lv_margin_columns_thunk:
    udiv r0, r3, r0
    bl FM_MovieViewXp4_margin
    ldr pc, =lv_margin_columns_call + 4
    .ltorg
    .size lv_margin_columns_thunk, . - lv_margin_columns_thunk

    /* The place of the picture on the screen. FM_MovieViewXp4_picture gets the request and this function's frame. */
    fm_hook_insn screen_picture_place_call, screen_picture_place_thunk, 0xeb00d49a
    .type screen_picture_place_thunk, %function
screen_picture_place_thunk:
    push {r0, r1, r4, lr}
    mov r1, fp
    bl FM_MovieViewXp4_picture
    pop {r0, r1, r4, lr}
    ldr ip, =screen_picture_place_call + 0x35270 /* the call's own target, 0x21209e0 */
    blx ip
    ldr pc, =screen_picture_place_call + 4
    .ltorg
    .size screen_picture_place_thunk, . - screen_picture_place_thunk

    /* FM_MovieViewXp4_modePairs answers for the movw/movt that loads the table's address into r3. The thunks pass the index the
     * code has in r0 and keep every other register. */
    .macro mode_pairs_site site
    fm_hook_insn sensor_mode_pairs_load_\site, sensor_mode_pairs_thunk_\site, 0xe30f3c3c
    .type sensor_mode_pairs_thunk_\site, %function
sensor_mode_pairs_thunk_\site:
    push {r0, r1, r2, r3, ip, lr}
    bl FM_MovieViewXp4_modePairs
    str r0, [sp, #12]
    pop {r0, r1, r2, r3, ip, lr}
    ldr pc, =sensor_mode_pairs_load_\site + 8
    .ltorg
    .size sensor_mode_pairs_thunk_\site, . - sensor_mode_pairs_thunk_\site
    .endm

    .irp site, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
    mode_pairs_site \site
    .endr
