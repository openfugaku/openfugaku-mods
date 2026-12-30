#ifndef FM_STOCK_MENU_EXR2_H
#define FM_STOCK_MENU_EXR2_H

#include <stdint.h>
#include <string.h>
#include "fm_stock_menu_exr2_facts.h"
#include "../../include/fm_stock_menu.h"

/* The longest stock list and the pages this boot has named. */
#define FM_STOCK_MENU_ROW_LIMIT 1000u
#define FM_STOCK_MENU_PAGE_LIMIT 160u

struct FM_StockMenuExr2Node;
struct FM_StockMenuExr2Child {
    int key;
    const struct FM_StockMenuExr2Node *node;
};
struct FM_StockMenuExr2Record {
    int word[FM_STOCK_MENU_EXR2_RECORD_WORDS];
};
/* The body's stock node: its first words, then the children and records
 * arrays whose offsets the target's menu descriptor gives. */
struct FM_StockMenuExr2Node {
    unsigned char prefix[FM_STOCK_MENU_EXR2_CHILDREN_OFFSET];
    const struct FM_StockMenuExr2Child *children;
    const struct FM_StockMenuExr2Record *records;
    unsigned char tail[FM_STOCK_MENU_EXR2_NODE_BYTES -
                       FM_STOCK_MENU_EXR2_CHILDREN_OFFSET - 8];
};

#define FM_StockMenuExr2_type(node) \
    (*(const int *)((const unsigned char *)(node) + FM_STOCK_MENU_EXR2_TYPE_OFFSET))
#define FM_StockMenuExr2_setting(node) \
    (*(const int *)((const unsigned char *)(node) + FM_STOCK_MENU_EXR2_SETTING_OFFSET))
static inline const struct FM_StockMenuExr2Node *FM_StockMenuExr2_parent(
    const struct FM_StockMenuExr2Node *node)
{
    uint32_t parent = 0;
    memcpy(&parent, (const unsigned char *)node + FM_STOCK_MENU_EXR2_PARENT_OFFSET,
           sizeof parent);
    return (const struct FM_StockMenuExr2Node *)(uintptr_t)parent;
}

/* Stock's root table, function-button page and Q slot picker, named at link
 * time. */
extern struct FM_StockMenuExr2Node *stock_menu_roots[] __asm__("menu_tree_roots");
extern struct FM_StockMenuExr2Node stock_fn_buttons __asm__("ui_qfn_fn_buttons_node");
int ui_setting_availability(unsigned int setting, unsigned int key);
int ui_translate_setting_value(int, unsigned int, int);

/* Stock's root table, UI mode and row listing. A host check replaces each
 * with its own tables and answers. */
#ifndef FM_STOCK_MENU_EXR2_ROOTS
#define FM_STOCK_MENU_EXR2_ROOTS() \
    ((const struct FM_StockMenuExr2Node *const *)stock_menu_roots)
#endif
#ifndef FM_STOCK_MENU_EXR2_MODE
#define FM_STOCK_MENU_EXR2_MODE() \
    (*(const volatile unsigned int *)FM_STOCK_MENU_MODE_ADDRESS)
#endif
#ifndef FM_STOCK_MENU_EXR2_AVAILABILITY
#define FM_STOCK_MENU_EXR2_AVAILABILITY(setting, key) \
    ui_setting_availability((setting), (key))
#endif

/* The place's node, page and key (fm_stock_place_nodes.h), and the mode
 * policy (modes.c). */
const struct FM_StockMenuExr2Node *FM_StockMenu_anchor(FM_StockMenuPlace place);
int FM_StockMenu_anchorKey(FM_StockMenuPlace place,
                           const struct FM_StockMenuExr2Node **page, unsigned int *key);
int FM_StockMenu_topHidden(FM_StockMenuPlace place);

#endif
