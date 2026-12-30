#ifndef FOCALIZED_MENU_QUICK_SLOTS_H
#define FOCALIZED_MENU_QUICK_SLOTS_H

/* EDIT/SAVE QUICK MENU: stock's page of sixteen assignment slots, drawn as
 * the tiles the Q app drew. The tree's body hook describes each slot as the
 * value of the function assigned to it. */

struct FM_MenuNode;
struct x70_menu_node;
struct x70_menu_row;

/* Whether `node` is the page the slots are listed on. */
int Focalized_MenuQuickSlots_page(const struct x70_menu_node *node);
/* Whether `row`, a child of that page, is one of its slots. */
int Focalized_MenuQuickSlots_slot(const struct x70_menu_row *row);
/* How many slots the page puts on a row. */
unsigned int Focalized_MenuQuickSlots_columns(void);
/* Describe slot `row` as the value of the function it holds. */
void Focalized_MenuQuickSlots_node(const struct x70_menu_row *row,
                                   struct FM_MenuNode *node);

#endif
