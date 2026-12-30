/* Stock navigation reaches the cursor through menu_cursor_set_node's word
 * store, without calling the visible-row helpers. Re-prepare the root window
 * there and route the pair of stock categories around a virtual mode through
 * that mode's cloned leaf. Stock saves the cursor before a category move and
 * restores it when its own dispatch refuses the mod-owned setting, so keep the
 * saved cursor on the same leaf. */
#include "internal.h"

extern unsigned char g_00c978f8[];

X70_SHARED struct x70_menu_node *x70_drive_last_leaf;

struct x70_menu_node *x70_drive_navigate_node(struct x70_menu_node *node)
{
    unsigned int i,rows=X70_DRIVE_STOCK_ROWS+x70_drive_mode_count;
    if(node==&x70_drive_root) {
        *(volatile unsigned int *)((unsigned char *)&menu_cursor+0x18)=rows;
        for(i=0;i<rows;i++)if(menu_cursor.status_20[i]>=3)
            menu_cursor.status_20[i]=0;
        return node;
    }
    for (i = 1; i < rows; ++i) {
        const struct x70_drive_mode *mode = x70_drive_mode_for_key(x70_drive_children[i].key);
        if (!mode || (!mode->plain && !mode->after))
            continue;

        struct x70_menu_node *before = x70_drive_children[i - 1].node;
        struct x70_menu_node *after = x70_drive_children[(i + 1) % rows].node;
        if ((x70_drive_last_leaf == before && node == after) ||
            (x70_drive_last_leaf == after && node == before))
            node = x70_drive_children[i].node;

        if (node == x70_drive_children[i].node) {
            *(volatile struct x70_menu_node **)g_00c978f8 = node;
            *(volatile unsigned int *)(g_00c978f8 + 8) = 0;
            break;
        }
    }
    if(node->parent_14==&x70_drive_root)x70_drive_last_leaf=node;
    return node;
}
