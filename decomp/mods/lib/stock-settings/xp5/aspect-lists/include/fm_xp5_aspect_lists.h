#ifndef FM_XP5_ASPECT_LISTS_H
#define FM_XP5_ASPECT_LISTS_H

#include <stdbool.h>

struct fm_menu_node;

enum FM_Xp5AspectListSurface {
    FM_XP5_ASPECT_LIST_FN,
    FM_XP5_ASPECT_LIST_POPUP,
    FM_XP5_ASPECT_LIST_TILE,
    FM_XP5_ASPECT_LIST_VALUE,
};

/* Replace the stock catalog ID with the artwork for the zero-based added row. */
typedef bool (*FM_Xp5AspectListArtwork)(enum FM_Xp5AspectListSurface surface,
                                        unsigned int row, unsigned int id);

/* Register once at FM_BootSettings. The feature supplies visibility and artwork replacement. */
bool FM_Xp5AspectLists_install(bool (*visible)(void), FM_Xp5AspectListArtwork replace_artwork);

/* Whether node is an IMAGE SIZE list that ends with a choice to keep or
 * discard: the menu's list or the Fn popup. The Q menu's tile is not one; its
 * dial sets each step for good. */
bool FM_Xp5AspectLists_isSizeChooser(const struct fm_menu_node *node);
/* Whether the menu is in such a list now. */
bool FM_Xp5AspectLists_inSizeChooser(void);

#endif
