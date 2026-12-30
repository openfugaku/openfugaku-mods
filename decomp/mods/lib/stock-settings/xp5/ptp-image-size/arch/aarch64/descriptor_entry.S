#include "x70mod.h"

.text
.balign 4

/* On a table miss w2 still holds the requested property. Stock has saved
 * x19-x22 and x30, and the miss continuation uses only w21 and the stack.
 * For IMAGE SIZE, x20 supplies the row to the existing builder branch. */
fm_hook_insn ptp_get_property_descriptor + 0x78, FM_StockSettingsXp5Ptp_descriptorMiss, 0x52800035
FM_StockSettingsXp5Ptp_descriptorMiss:
    mov w0, w2
    bl FM_StockSettingsXp5Ptp_missing
    cbz x0, 1f
    mov x20, x0
    b ptp_get_property_descriptor + 0x1a8
1:
    mov w21, #1
    b ptp_get_property_descriptor + 0x7c
