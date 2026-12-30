#include "x70mod.h"
#include "menu_xp5_registry_target.generated.h"

.text
.balign 4

/* menu_cursor_change_level stores the active node at +0x7c, +0x134 and +0x1a0
 * on the X-E5, the X-T5 and the X-S20. Each body's store word is target data
 * (menu_cursor_store_saved, _parent, _child): it is the hook's old word and the
 * replayed instruction, and its Rt field names the register to map. */
/* The hooks run inside stock functions. Preserve caller-saved registers
 * and flags around the menu binding; x19-x29 follow the normal ABI. */
.macro bind_cursor reg, callback
    sub sp, sp, #176
    stp x0, x1, [sp]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x30, [sp, #144]
    mrs x16, nzcv
    str x16, [sp, #160]
    mov x0, \reg
    mov x1, x5
    bl \callback
    str x0, [sp, #168]
    ldr x16, [sp, #160]
    msr nzcv, x16
    ldp x18, x30, [sp, #144]
    ldp x16, x17, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp]
    ldr \reg, [sp, #168]
    add sp, sp, #176
.endm

/* Map the stored register through callback, then replay the stock 64-bit STR
 * (unsigned offset). */
.macro map_store word, callback
.if (((\word) >> 22) != 0x3e4) || (((\word) & 31) == 31) || ((((\word) >> 5) & 31) == 31)
    .error "menu cursor store word is not str xN, [xM, #imm]"
.endif
.irp r, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30
.if ((\word) & 31) == \r
    bind_cursor x\r, \callback
.endif
.endr
    .inst \word
.endm

fm_hook_insn menu_cursor_change_level + 0x7c, FM_MenuStock_storeSaved, MENU_XP5_REGISTRY_MENU_CURSOR_STORE_SAVED
FM_MenuStock_storeSaved:
    map_store MENU_XP5_REGISTRY_MENU_CURSOR_STORE_SAVED, FM_MenuStock_mapCursor
    b menu_cursor_change_level + 0x80

fm_hook_insn menu_cursor_change_level + 0x134, FM_MenuStock_storeParent, MENU_XP5_REGISTRY_MENU_CURSOR_STORE_PARENT
FM_MenuStock_storeParent:
    map_store MENU_XP5_REGISTRY_MENU_CURSOR_STORE_PARENT, FM_MenuStock_mapCursor
    b menu_cursor_change_level + 0x138

fm_hook_insn menu_cursor_change_level + 0x1a0, FM_MenuStock_storeChild, MENU_XP5_REGISTRY_MENU_CURSOR_STORE_CHILD
FM_MenuStock_storeChild:
    map_store MENU_XP5_REGISTRY_MENU_CURSOR_STORE_CHILD, FM_MenuStock_enterPicker
    b menu_cursor_change_level + 0x1a4
