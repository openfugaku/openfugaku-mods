/* X100T 1.11 stock-choice preview context: the X30 node and cursor ABI with
 * the X100T cursor and quick-menu constants.
 *
 * Node (44 bytes, facts menu_tree descriptor): menu kind +0x00, setting +0x08,
 * children +0x20 ({key,node} rows). Cursor (menu_cursor, main 0xc8c0e0): node
 * +0x00, selection +0x08, active +0x1350: X100T ui_menu_get_cursor_field_1368
 * 0x008a10ec (an identical pair of X70 0x008a1124) loads [0xc8c0e0+0x1350]
 * (X30 +0x134c with 181 roots; X100T has 182). Quick menu kind 0xa0 is
 * UI_MENU_KIND_QUICK in the X100T enum (root 160; X30 0x9f, X70 0xad). */
#include "../include/x70_settings_preview.h"
#include <stddef.h>

struct x100t_preview_node {
    int kind_0;
    int type_4;
    int setting_8;
    int unknown_c[5];
    const struct x100t_preview_child *children_20;
    const void *records_24;
    unsigned short value_28;
};
struct x100t_preview_child { int key; const struct x100t_preview_node *node; };
typedef char x100t_preview_node_size[sizeof(struct x100t_preview_node) == 44 ? 1 : -1];
typedef char x100t_preview_children_offset[
    offsetof(struct x100t_preview_node, children_20) == 0x20 ? 1 : -1];

#define X100T_CURSOR_SELECTION 0x08u
#define X100T_CURSOR_ACTIVE 0x1350u
#define X100T_QUICK_MENU_KIND 0xa0

extern unsigned char menu_cursor[];

static const struct x100t_preview_node *cursor_node(void)
{
    if (!*(const volatile int *)(menu_cursor + X100T_CURSOR_ACTIVE)) return 0;
    return *(const struct x100t_preview_node *const volatile *)menu_cursor;
}

int x70_settings_preview_is_ordinary(unsigned int id)
{
    const struct x100t_preview_node *node = cursor_node();
    return node && node->kind_0 != X100T_QUICK_MENU_KIND && (unsigned int)node->setting_8 == id;
}

int x70_settings_preview_context(unsigned int id)
{
    const struct x100t_preview_node *node = cursor_node();
    unsigned int selection;

    if (!node) return 0;
    if (node->kind_0 != X100T_QUICK_MENU_KIND) return (unsigned int)node->setting_8 == id;
    selection = *(const volatile unsigned int *)(menu_cursor + X100T_CURSOR_SELECTION);
    if (node->children_20 && node->children_20[selection].node &&
        (unsigned int)node->children_20[selection].node->setting_8 == id)
        return 2;
    return 0;
}

const unsigned int x70_settings_preview_quick_kind = X100T_QUICK_MENU_KIND;
