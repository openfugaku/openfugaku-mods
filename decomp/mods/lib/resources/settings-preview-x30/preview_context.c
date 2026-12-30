/* X30 1.03 stock-choice preview context; this cursor and node ABI is not X70's.
 *
 * Node (44 bytes, facts menu_tree descriptor): menu kind +0x00, setting +0x08,
 * children +0x20 ({key,node} rows). Cursor (menu_cursor, main 0xcc8b80): node
 * +0x00, selection +0x08, active +0x134c: X30 ui_menu_get_cursor_field
 * 0x008a10ec loads [0xcc8b80+0x134c] (X70 0x008a1124: +0x1368; X30's saved
 * per-root array is 181 roots, not 188). Quick menu kind 0x9f is
 * UI_MENU_KIND_QUICK in the X30 enum (X70: 0xad). */
#include "../include/x70_settings_preview.h"
#include <stddef.h>

struct x30_preview_node {
    int kind_0;
    int type_4;
    int setting_8;
    int unknown_c[5];
    const struct x30_preview_child *children_20;
    const void *records_24;
    unsigned short value_28;
};
struct x30_preview_child { int key; const struct x30_preview_node *node; };
typedef char x30_preview_node_size[sizeof(struct x30_preview_node) == 44 ? 1 : -1];
typedef char x30_preview_children_offset[
    offsetof(struct x30_preview_node, children_20) == 0x20 ? 1 : -1];

#define X30_CURSOR_SELECTION 0x08u
#define X30_CURSOR_ACTIVE 0x134cu
#define X30_QUICK_MENU_KIND 0x9f

extern unsigned char menu_cursor[];

static const struct x30_preview_node *cursor_node(void)
{
    if (!*(const volatile int *)(menu_cursor + X30_CURSOR_ACTIVE)) return 0;
    return *(const struct x30_preview_node *const volatile *)menu_cursor;
}

int x70_settings_preview_is_ordinary(unsigned int id)
{
    const struct x30_preview_node *node = cursor_node();
    return node && node->kind_0 != X30_QUICK_MENU_KIND && (unsigned int)node->setting_8 == id;
}

int x70_settings_preview_context(unsigned int id)
{
    const struct x30_preview_node *node = cursor_node();
    unsigned int selection;

    if (!node) return 0;
    if (node->kind_0 != X30_QUICK_MENU_KIND) return (unsigned int)node->setting_8 == id;
    selection = *(const volatile unsigned int *)(menu_cursor + X30_CURSOR_SELECTION);
    if (node->children_20 && node->children_20[selection].node &&
        (unsigned int)node->children_20[selection].node->setting_8 == id)
        return 2;
    return 0;
}

const unsigned int x70_settings_preview_quick_kind = X30_QUICK_MENU_KIND;
