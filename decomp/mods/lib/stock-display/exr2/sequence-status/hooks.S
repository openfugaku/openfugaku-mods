/* Preserve the stock policy calculation and filter only its shutter result. */
#include "x70mod.h"
.arm
.text
.balign 4
.global FM_StockDisplay_sequenceShutterReturn
.type FM_StockDisplay_sequenceShutterReturn, %function
FM_StockDisplay_sequenceShutterReturn:
    push {r1-r3,r12,lr}
    sub sp,sp,#4
    mov r1,r4
    bl FM_StockDisplay_sequenceShutterColor
    add sp,sp,#4
    pop {r1-r3,r12,lr}
    sub sp,r11,#8
    b overlay_descriptor_primary_adjustment + 0x70
.size FM_StockDisplay_sequenceShutterReturn, .-FM_StockDisplay_sequenceShutterReturn
fm_hook_insn overlay_descriptor_primary_adjustment + 0x6c, FM_StockDisplay_sequenceShutterReturn, 0xe24bd008
