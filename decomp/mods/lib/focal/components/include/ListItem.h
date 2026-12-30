#ifndef FOCAL_LIST_ITEM_H
#define FOCAL_LIST_ITEM_H

#include "clay.h"
#include "focal_list_page.h"

enum Focal_ListItemAppearance {
    FOCAL_LIST_ITEM_MENU,
    FOCAL_LIST_ITEM_OPTION,
    FOCAL_LIST_ITEM_GROUPED,
    FOCAL_LIST_ITEM_GROUPED_PAGE,
    FOCAL_LIST_ITEM_PAGE,
};

struct Focal_ListItemProps {
    const struct Focal_Row *row;
    enum Focal_ListItemAppearance appearance;
    unsigned char accent, clip_label, force_disclosure;
    Clay_Color disclosure;
    /* Text color of the label and value; alpha 0 uses the theme's (dimmed when the row is
     * disabled). */
    Clay_Color ink;
    /* Text color of the value alone; alpha 0 uses `ink`. A disabled or custom-setting row keeps
     * its own colors. */
    Clay_Color value_ink;
#ifdef XP4_TARGET
    /* 1 draws no separator above the row: the caller draws its own. */
    unsigned char no_separator;
#endif
};

void Focal_ListItem(struct Focal_ListItemProps props);
#define FOCAL_LIST_ITEM(...) Focal_ListItem((struct Focal_ListItemProps){__VA_ARGS__})

#endif
