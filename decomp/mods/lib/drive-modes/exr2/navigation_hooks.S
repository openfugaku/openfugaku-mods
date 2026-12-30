/* Stock descends DRIVE categories through menu_cursor_set_node's word store.
 * Prepare the root row window and keep the mod-owned category selected. */
#include "x70mod.h"
.arm
.text
.balign 4
.global x70_drive_store_hook
.type x70_drive_store_hook, %function
x70_drive_store_hook:
    push {r0-r3, r12, lr}
    bl x70_drive_navigate_node
    str r0, [sp]
    pop {r0-r3, r12, lr}
    str r0, [r3]
    b menu_cursor_set_node + 0x14
.size x70_drive_store_hook, .-x70_drive_store_hook

fm_hook_insn menu_cursor_set_node + 0x10, x70_drive_store_hook, 0xe5830000
