#ifndef FM_MENU_MODEL_COST_H
#define FM_MENU_MODEL_COST_H

/* A host check counts the table rows the menu model's lookups visit
 * (lib/menu-tree/exr2/tests/model_cost_check.c): re-entering the menu reads
 * every node, so a lookup that walks a whole table costs that many rows for
 * each node. A camera build counts nothing. */
#ifdef FM_MENU_MODEL_COST
extern unsigned int FM_MenuModel_rowsVisited;
#define FM_MENU_MODEL_VISIT() (++FM_MenuModel_rowsVisited)
#else
#define FM_MENU_MODEL_VISIT() ((void)0)
#endif

#endif
