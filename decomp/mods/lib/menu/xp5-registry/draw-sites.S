#include "menu_xp5_registry_target.generated.h"

/* Where each draw-lookup.S thunk resumes: the stock word after its site.
 * These are absolute symbols in a file of their own, so that draw-lookup.S
 * refers to them through relocations (see there). */
.macro resume name, site
    .globl \name\()_resume
    .set \name\()_resume, \site + 4
.endm

resume FM_MenuStock_rowDrawLookup, MENU_XP5_REGISTRY_MENU_DRAW_ROW_SITE
resume FM_MenuStock_choiceDrawLookup, MENU_XP5_REGISTRY_MENU_DRAW_CHOICE_SITE
resume FM_MenuStock_captionDrawLookup, MENU_XP5_REGISTRY_MENU_DRAW_CAPTION_SITE
resume FM_MenuStock_listInfoLookupEntry, MENU_XP5_REGISTRY_MENU_DRAW_LIST_INFO_SITE
resume FM_MenuStock_tabOrdinalCompare, MENU_XP5_REGISTRY_MENU_TAB_ORDINAL_SITE
resume FM_MenuStock_tabKeyCompare, MENU_XP5_REGISTRY_MENU_TAB_KEY_SITE
