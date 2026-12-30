#ifndef FOCALIZED_MENU_STRUCTURE_X70_110_H
#define FOCALIZED_MENU_STRUCTURE_X70_110_H

#include "target_facts.generated.h"
#include "focal_footer.h"

struct x70_menu_node;
#define FOCALIZED_X70_PLAYBACK_ROOT ((struct x70_menu_node *)FOCALIZED_PLAYBACK_ROOT_ADDRESS)
struct Focal_Grid;
const struct Focal_Grid *Focalized_menuGrid_x70_110(const struct x70_menu_node *node);

#include "menu_model.h"

/* Artwork resource `resource` as Focalized UI draws it (Focalized_MenuItem's
 * icon_resource form): a font glyph, or a stock or mod vector id (prepared,
 * for a declaration that records its vector), or 0. A text resource gives
 * the icon stock draws beside it. */
unsigned int Focalized_x70Artwork(unsigned int resource);

/* SET/CANCEL on a Q tile's assignment choices. */
extern const struct Focal_FooterHint Focalized_qSlotHints_x70_110[2];

/* Commit choice `key` of the stock choice table `node` as stock's menu does
 * (qfn_stock_menu_apply). Not inlined: walkthroughs observe its entry as the
 * native commit. */
struct x70_menu_node;
struct qfn_stock_action;
__attribute__((noinline))
void Focalized_menuCommitStockChoice(const struct x70_menu_node *node,
                                    const struct qfn_stock_action *setting,
                                    unsigned int key);

#endif
