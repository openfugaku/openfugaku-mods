/* Keep the X30 font bank below 0x7c0000.
 *
 * flashloader_overlay_action (X30 1.03 main 0x94d744, family-identical to
 * X70 0x94bb8c) is the only reader of the seven-row font table at 0xb28e88:
 * it bounds the row with `cmp r0, #6`, then loads row r0's blocks of 0x20000
 * bytes to 0x6e0000. Row 1 (FONT_BIG5, UI language 6, Traditional Chinese)
 * is 11 blocks and ends at 0x840000; every other row ends at or below
 * 0x7c0000. The X30 target places
 * mod storage in 0x7c0000..0x840000 and requires this
 * part in every image ("required_libs"; tools/bringup/locators/memory_map.py
 * GUARDED_FONT_ROWS), so row 1 is
 * replaced by row 5 (FONT_LATIN) before the bound check uses it. Both stock
 * callers (the language-change loader and the flash-loader service's boot
 * load) pass through this check. */
#include "x70mod.h"

    .syntax unified
    .arm
    .text

    fm_hook_insn flashloader_overlay_action+0x8, FM_languageFontRow, 0xe3500006    /* cmp r0, #6 */

    .align 2
    .global FM_languageFontRow
    .type FM_languageFontRow, %function
FM_languageFontRow:
    cmp r0, #1                  /* FONT_BIG5 */
    moveq r0, #5                /* FONT_LATIN */
    cmp r0, #6                  /* the replaced instruction */
    b flashloader_overlay_action+0xc
    .size FM_languageFontRow, .-FM_languageFontRow
