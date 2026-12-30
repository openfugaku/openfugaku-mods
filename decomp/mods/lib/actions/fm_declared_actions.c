/* The table of declared actions, written by the build (generate.py). */
#define FM_ACTION_TABLE
#include "fm_action_declarations.h"
#include <stddef.h>

/* The camera's UI language, for translated text (fm_i18n.py). The body's
 * action provider defines it where it reads the language; this default
 * answers unknown, so every declared text shows in English. */
__attribute__((weak)) unsigned int FM_Text_language(void)
{
    return 0u;
}

/* Passive host inspection only; the linker keeps this unloaded contract so
 * validators can read the compiler's FM_ActionDecl layout without DWARF.
 * Host checks link Mach-O, which spells a section segment,section. */
#if defined(__APPLE__)
#define FM_ACTION_LAYOUT_SECTION "__DATA,__x70_act_layout"
#else
#define FM_ACTION_LAYOUT_SECTION ".x70mod.action_layout"
#endif
const unsigned int FM_actionLayout[9]
__attribute__((used, aligned(4), section(FM_ACTION_LAYOUT_SECTION))) = {
    0x58414c59u, 1u, sizeof(struct FM_ActionDecl),
    offsetof(struct FM_ActionDecl, name),
    offsetof(struct FM_ActionDecl, assign),
    offsetof(struct FM_ActionDecl, run),
    offsetof(struct FM_ActionDecl, choice_count),
    offsetof(struct FM_ActionDecl, count),
    offsetof(struct FM_ActionDecl, option_limit)
};
