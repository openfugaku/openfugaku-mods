#include "x70mod.h"
.syntax unified
.arm

/* r0 setting, r1 menu key: film_raw_update decides, then resumes stock. */
.section .text.film_raw_update_gate,"ax",%progbits
.balign 4
.global film_raw_update_gate
.type film_raw_update_gate,%function
film_raw_update_gate:
    b film_raw_update
.size film_raw_update_gate,.-film_raw_update_gate
.global film_raw_update_stock
.type film_raw_update_stock,%function
film_raw_update_stock:
    push {r3, r4, r5, r6, r11, lr}
    b ui_update_raw_conversion_setting+4
.size film_raw_update_stock,.-film_raw_update_stock

fm_hook_insn ui_update_raw_conversion_setting, film_raw_update_gate, 0xe92d4878
