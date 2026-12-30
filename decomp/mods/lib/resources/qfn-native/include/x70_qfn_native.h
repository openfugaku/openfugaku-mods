#ifndef X70_QFN_NATIVE_H
#define X70_QFN_NATIVE_H
#include "x70_qfn_menu.h"
/* X70 1.10 composed native catalogs. Call after enrollment and before
 * entering either screen. Repeated calls refresh later declarations; they
 * do not rebuild Q tiles or change stock assignment bytes. */
int x70_qfn_native_bind(void);
extern struct x70_menu_node x70_qfn_native_assignment_node;
/* A setting's Q choice node in the composed Q catalog (stock settings and
 * enrolled mod settings), whether or not a Q tile shows it; null if none. */
const struct x70_menu_node *x70_qfn_native_value_node(unsigned int setting);
const struct x70_qfn_binding *x70_qfn_native_q_assignment_binding(
    unsigned int setting, unsigned int key);
/* Q tile `tile`'s assignment choices as composed for EDIT/SAVE QUICK MENU (its
 * setting and choice rows, stock assignments and enrolled mod settings);
 * null for a tile past X70_QFN_TILES or before the first bind. */
const struct x70_menu_node *x70_qfn_native_q_slot(unsigned int tile);
/* The live choice count of a composed Q assignment or Fn assignment node;
 * zero for any other node, whose reader must scan its terminator. */
unsigned int x70_qfn_native_choice_count(const struct x70_menu_node *node);
#endif
