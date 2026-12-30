#ifndef FM_MENU_KIND_H
#define FM_MENU_KIND_H

enum FM_MenuKind {
    FM_MenuKind_PAGE,      /* opens to show its children */
    FM_MenuKind_GROUP,     /* children shown in place, under an optional title */
    FM_MenuKind_VALUE,     /* shows one action; opens a picker for it */
    FM_MenuKind_COMMAND,   /* runs a command action when activated */
    FM_MenuKind_INFO,      /* only displays */
    FM_MenuKind_LINK,      /* refers to a node owned elsewhere */
};

#if defined(__APPLE__)
/* Host checks use Mach-O's segment,section spelling. */
#define FM_MENU_OWNER_LAYOUT_SECTION_ "__DATA,__x70_owner"
#else
#define FM_MENU_OWNER_LAYOUT_SECTION_ ".x70mod.walkthrough_owner_layout"
#endif

/* Export a legacy row's declared kind as unloaded host metadata. */
#define X70_MENU_ITEM_KIND(name, kind) \
    const unsigned int FM_menu_kind_##name \
    __attribute__((section(FM_MENU_OWNER_LAYOUT_SECTION_), used, aligned(4))) = FM_MenuKind_##kind

/* This page's children come from a computed list of registered records. */
#define X70_MENU_COMPUTED_ROWS(page) \
    const unsigned int FM_menu_computed_rows_##page \
    __attribute__((section(FM_MENU_OWNER_LAYOUT_SECTION_), used, aligned(4))) = 1

#endif
