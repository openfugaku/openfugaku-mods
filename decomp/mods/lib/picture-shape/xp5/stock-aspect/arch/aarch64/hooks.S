#include "x70mod.h"

.text
.balign 4

/* ui_aspect_apply keeps its argument in w19 before it reads anything else.
 * Its frame record is saved by then, so the thunk may call and read the
 * address it returns to from that record. The hook is a
 * branch, which the SD card loader writes after start; a start from flash
 * calls ui_aspect_apply before such code is mapped, so this does not serve
 * that delivery. */
fm_hook_insn ui_aspect_apply + 0xc, FM_StockAspectApply_thunk, 0x2a0003f3
FM_StockAspectApply_thunk:
    ldr x1, [x29, #8]
    bl FM_StockAspectApply_code
    mov w19, w0
    b ui_aspect_apply + 0x10

/* Stock keeps its settings in flash in two journals, the main one and the
 * custom settings one. Each save copies the settings store into its record with
 * one fuji_copy call; those calls also take out the codes stock does not offer. */
fm_hook_call fuji_native_settings_save, fuji_copy, 2, FM_StockAspectSettings_copy
fm_hook_call fuji_native_custom_settings_save, fuji_copy, 1, FM_StockAspectCustom_copy
