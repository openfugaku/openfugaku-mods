#include "x70mod.h"

/* The UI task's tick (lib/movie-preview) before its blocking receive: the UI
 * message step's only call to ui_receive_event (X-E5 1.12).
 * Tail-call stock with the original LR and no frame left on the stack. */

.text
.balign 4
.global FM_MoviePreviewXp5_messageStepHook
.type FM_MoviePreviewXp5_messageStepHook, %function
FM_MoviePreviewXp5_messageStepHook:
    stp x0, x1, [sp, #-32]!
    stp x2, x30, [sp, #16]
    adrp x16, FM_MoviePreview_tick
    add x16, x16, :lo12:FM_MoviePreview_tick
    ldar x16, [x16]
    cbz x16, 1f
    blr x16
1:
    ldp x2, x30, [sp, #16]
    ldp x0, x1, [sp], #32
    b ui_receive_event
.size FM_MoviePreviewXp5_messageStepHook, . - FM_MoviePreviewXp5_messageStepHook

fm_hook_call ui_message_step, ui_receive_event, 1, FM_MoviePreviewXp5_messageStepHook
