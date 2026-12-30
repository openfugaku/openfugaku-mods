#include "x70mod.h"
#include "menu_xp5_registry_target.generated.h"

.text
.balign 4

/* Each thunk resumes at `<thunk>_resume`, the stock word after its site,
 * defined in draw-sites.S. A site is a number from a target field, and a
 * number as the operand of `b` assembles as a displacement from the branch
 * with no relocation: `b SITE + 4` lands SITE bytes past the thunk. A symbol
 * this file does not define keeps the relocation, and the linker encodes the
 * displacement to the stock address. */

/* The draw readers use the registry rather than the active cursor. Replace
 * each registry lookup call, retaining its original argument and return ABI.
 * Each site is the address of the stock `bl menu_registry_lookup` and its word:
 * both are target data (menu_draw_*_site, menu_draw_*_word). */
.macro draw_lookup name, site, word, lookup
    fm_hook_insn \site, \name, \word
\name:
    bl \lookup
    b \name\()_resume
.endm

draw_lookup FM_MenuStock_rowDrawLookup, MENU_XP5_REGISTRY_MENU_DRAW_ROW_SITE, MENU_XP5_REGISTRY_MENU_DRAW_ROW_WORD, FM_MenuStock_drawLookup

/* These readers pass the setting in w1. A copied picker can reuse a stock
 * registry index, so its descriptors and captions need the same
 * disambiguation as its list metadata. */
draw_lookup FM_MenuStock_choiceDrawLookup, MENU_XP5_REGISTRY_MENU_DRAW_CHOICE_SITE, MENU_XP5_REGISTRY_MENU_DRAW_CHOICE_WORD, FM_MenuStock_listInfoLookup
draw_lookup FM_MenuStock_captionDrawLookup, MENU_XP5_REGISTRY_MENU_DRAW_CAPTION_SITE, MENU_XP5_REGISTRY_MENU_DRAW_CAPTION_WORD, FM_MenuStock_listInfoLookup
draw_lookup FM_MenuStock_listInfoLookupEntry, MENU_XP5_REGISTRY_MENU_DRAW_LIST_INFO_SITE, MENU_XP5_REGISTRY_MENU_DRAW_LIST_INFO_WORD, FM_MenuStock_listInfoLookup


/* The ordinal and key readers walk up to the tab, then scan its root's
 * child pointers. A copied tab still belongs to the same stock child slot.
 * Preserve all live registers and replace only the comparison flags. The
 * original compare handles equal pointers, including the FUJIMOD shadow root. */
.macro tab_compare name, child, tab, child_slot
\name:
    cmp \child, \tab
    b.eq 1f
    sub sp, sp, #160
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
    mov x0, \tab
    bl FM_MenuStock_tabIdentity
    ldr x16, [sp, #\child_slot]
    cmp x16, x0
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
    add sp, sp, #160
1:
    b \name\()_resume
.endm

/* The compare sites are target data (menu_tab_ordinal_site, menu_tab_key_site).
 * Both bodies compare with `cmp x3, x1` (0xeb01007f) and `cmp x0, x20` (0xeb14001f). */
fm_hook_insn MENU_XP5_REGISTRY_MENU_TAB_ORDINAL_SITE, FM_MenuStock_tabOrdinalCompare, 0xeb01007f
tab_compare FM_MenuStock_tabOrdinalCompare, x3, x1, 24
fm_hook_insn MENU_XP5_REGISTRY_MENU_TAB_KEY_SITE, FM_MenuStock_tabKeyCompare, 0xeb14001f
tab_compare FM_MenuStock_tabKeyCompare, x0, x20, 0
