#ifndef FM_MENU_SHADOW_CHOICES_H
#define FM_MENU_SHADOW_CHOICES_H

#include <stdbool.h>

#include "fm_menu_xp5.h"

struct fm_menu_shadow_choice {
    struct fm_menu_node node;
    unsigned int count;
    unsigned int context;
    int (*current)(unsigned int context);
    int (*apply)(unsigned int context, unsigned int value);
    /* Null when the captions are permanent. Otherwise sets the strings of the
     * list, or of this choice's open detail. */
    void (*present)(const struct fm_menu_shadow_choice *choice, bool open);
};

/* The current option as stock asks for it while cursor is the menu's node. */
static inline int FM_MenuShadow_choiceShown(const struct fm_menu_shadow_choice *choice,
                                            const struct fm_menu_node *cursor)
{
    const int current = choice->current(choice->context);
    if (choice->present && (cursor == &choice->node || cursor == choice->node.parent))
        choice->present(choice, cursor == &choice->node);
    return current;
}

/* The caller owns count + 1 child rows and caption records. */
int FM_MenuShadow_choice(struct fm_menu_shadow_choice *choice,
                         const struct fm_menu_node *layout, struct fm_menu_node *parent,
                         int setting, uint32_t title, const uint32_t *labels,
                         struct fm_menu_row *rows, uint32_t (*records)[FM_MENU_RECORD_BYTES / 4]);
int FM_MenuShadow_choiceCommit(const struct fm_menu_shadow_choice *choice, unsigned int value);

#endif
