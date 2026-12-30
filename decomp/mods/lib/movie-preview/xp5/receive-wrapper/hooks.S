#include "x70mod.h"

/* The UI task's tick (lib/movie-preview) before its blocking receive: the call of
 * dispatch_receive_message in ui_receive_wrapper (GFX100RF 1.14, as on the X-H2S).
 * Tail-call stock with the original LR and no frame left on the stack. */

.text
.balign 4
.global FM_MoviePreviewXp5_receiveWrapperHook
.type FM_MoviePreviewXp5_receiveWrapperHook, %function
FM_MoviePreviewXp5_receiveWrapperHook:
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
    b dispatch_receive_message
.size FM_MoviePreviewXp5_receiveWrapperHook, . - FM_MoviePreviewXp5_receiveWrapperHook

fm_hook_call ui_receive_wrapper, dispatch_receive_message, 1, FM_MoviePreviewXp5_receiveWrapperHook
