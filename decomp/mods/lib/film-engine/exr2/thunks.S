#include "x70mod.h"
.syntax unified
.arm
.section .text.film_matrix_thunk,"ax"
.global film_matrix_thunk
.type film_matrix_thunk,%function
film_matrix_thunk:
    mov r2, r5
    b film_matrix_lookup
.size film_matrix_thunk, .-film_matrix_thunk

.section .text.film_chroma_thunk,"ax"
.global film_chroma_thunk
.type film_chroma_thunk,%function
film_chroma_thunk:
    mov r2, r4
    b film_chroma_lookup
.size film_chroma_thunk, .-film_chroma_thunk

.section .text.film_still_chroma_thunk,"ax"
.global film_still_chroma_thunk
.type film_still_chroma_thunk,%function
film_still_chroma_thunk:
    mov r2, r4
    b film_still_chroma_lookup
.size film_still_chroma_thunk, .-film_still_chroma_thunk

/* Replaces cpy r4, r1 after the builder saved lr; no flags are live. */
.section .text.film_still_thunk,"ax"
.global film_still_thunk
.type film_still_thunk,%function
film_still_thunk:
    mov r4, r1
    push {r0-r3, r12, lr}
    mov r0, r1
    bl film_still_latch
    pop {r0-r3, r12, lr}
    b scan_compute_base_coefficients+0x14
.size film_still_thunk, .-film_still_thunk
