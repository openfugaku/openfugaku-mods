/* Verified entry guard: preserve original arguments and stack alignment;
 * calls that no mod row consumes execute the displaced stock prologue
 * verbatim. (Moved from snap-focus; lib/menu owns this entry.) */
#include "x70mod.h"
.syntax unified
.arm
.text
.balign 4
.global x70_menu_dispatch_thunk
.type x70_menu_dispatch_thunk, %function
x70_menu_dispatch_thunk:
    push {r0-r3,r12,lr}
    bl x70_menu_dispatch
    cmn r0, #1
    beq 1f
    add sp, sp, #16
    pop {r12,pc}
1:
    pop {r0-r3,r12,lr}
    push {r4,r5,r6,r7,r8,r11,lr}
    b menu_cursor_dispatch_event+4
.size x70_menu_dispatch_thunk, .-x70_menu_dispatch_thunk
fm_hook_insn menu_cursor_dispatch_event, x70_menu_dispatch_thunk, 0xe92d49f0

/* overlay_draw_grid_resource entry: lib/menu owns this word so every mod that
 * observes or substitutes grid resources shares one hook. */
.balign 4
.global x70_menu_grid_resource_thunk
.type x70_menu_grid_resource_thunk, %function
x70_menu_grid_resource_thunk:
    push {r0-r3,r12,lr}
    bl x70_menu_grid_resource
    cmn r0, #1
    beq 1f
    add sp, sp, #16
    pop {r12,pc}
1:
    pop {r0-r3,r12,lr}
    push {r11,lr}
    b overlay_draw_grid_resource+4
.size x70_menu_grid_resource_thunk, .-x70_menu_grid_resource_thunk
fm_hook_insn overlay_draw_grid_resource, x70_menu_grid_resource_thunk, 0xe92d4800

#include "menu_read_return.h"
