/* UI priority events bypass the ordinary reader. Preserve the native AAPCS
 * arguments and replay the target's own first instruction when the event
 * passes; the entry prologue differs between bodies. */
#include "x70mod.h"
.arm
.text
.balign 4
.global FM_InputMovieAction_entry
.type FM_InputMovieAction_entry, %function
FM_InputMovieAction_entry:
    push {r0-r3,r12,lr}
    bl FM_InputMovieAction_asked
    cmp r0,#0
    pop {r0-r3,r12,lr}
    bxne lr
    .word FM_TARGET_STOCK_WORD(ui_enqueue_priority_record_event)
    b ui_enqueue_priority_record_event + 4
.size FM_InputMovieAction_entry, .-FM_InputMovieAction_entry
fm_hook_insn_target ui_enqueue_priority_record_event, FM_InputMovieAction_entry, \
    FM_STOCK_WORD(ui_enqueue_priority_record_event), \
    FM_TARGET_STOCK_WORD(ui_enqueue_priority_record_event)
