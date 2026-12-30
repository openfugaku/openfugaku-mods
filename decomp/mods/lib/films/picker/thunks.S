#include "x70mod.h"
.syntax unified
.arm
/* Preserve the conditional MOV's flags and every register except r0. */
.section .text.film_visible_count_thunk,"ax"
.global film_visible_count_thunk
.type film_visible_count_thunk,%function
film_visible_count_thunk:
    beq 1f
    ldr r0, =film_visible_count
    ldr r0, [r0]
1:  b ui_special_record_mode_setting_count+0x10c
.size film_visible_count_thunk, .-film_visible_count_thunk
