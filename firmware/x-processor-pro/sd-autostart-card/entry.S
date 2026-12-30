/* The stock UI event routine branches here instead of running its first instruction. */
    .syntax unified
    .arm
    .section .text.entry, "ax"
    .global fm_card_entry
fm_card_entry:
    push {r0-r3, r12, lr}
    bl fm_card_run
    pop {r0-r3, r12, lr}
    push {r4-r11, lr}          /* The replaced instruction. */
    b fm_ui_event_continue
