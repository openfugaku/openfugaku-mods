/* Approved native roots are leases for the active page path. Logical page
 * identities and cursor keys remain owned by their individual declarations. */
#include "internal.h"
#include "menu_roots.h"

static const unsigned char roots[] = X70_MENU_PAGE_SLOTS;
X70_SHARED static unsigned int owners[X70_MENU_PAGE_SLOT_COUNT];
X70_SHARED static int saved_keys[MAX_ITEMS];
X70_SHARED static unsigned char have_saved_key[MAX_ITEMS];
static int on_active_path(const struct x70_menu_node *wanted, int root);

#ifdef X70_MENU_PAGE_RESERVED_ROOT
extern const struct x70_menu_item X70_MENU_PAGE_RESERVED_SYMBOL __attribute__((weak));
#endif

static int page_root_allowed(unsigned int index, int root)
{
#ifdef X70_MENU_PAGE_RESERVED_ROOT
    const struct x70_menu_item *reserved = &X70_MENU_PAGE_RESERVED_SYMBOL;
    if (reserved && x70_menu_items[index] == reserved)
        return root == X70_MENU_PAGE_RESERVED_ROOT;
    /* The reserved page's descendants retain the qualified 162/165 path;
     * 161 remains available to unrelated first-level cards. */
    if (root == roots[0] && on_active_path(0, X70_MENU_PAGE_RESERVED_ROOT))
        return 0;
    return root != X70_MENU_PAGE_RESERVED_ROOT;
#else
    (void)index;
    (void)root;
    return 1;
#endif
}

/* Whether root is one of the approved native roots cards lease. */
int x70_menu_page_slot_root(unsigned int root)
{
    unsigned int slot;
    for (slot = 0; slot < X70_MENU_PAGE_SLOT_COUNT; ++slot)
        if (roots[slot] == root) return 1;
    return 0;
}

static int on_active_path(const struct x70_menu_node *wanted, int root)
{
    const struct x70_menu_node *node;
    if (!READ(menu_cursor.active_1368)) return 0;
    for (node = READ(menu_cursor.node_0); node; node = node->parent_14)
        if (wanted ? node == wanted : node->index_0 == root) return 1;
    return 0;
}

static void set_page_index(unsigned int index, int root)
{
    unsigned int i;
    const struct x70_menu_item *page = x70_menu_items[index];
    x70_menu_nodes[index].index_0 = root;
    for (i = 0; i < x70_menu_item_count; ++i)
        if (!x70_menu_items[i]->page && x70_menu_items[i]->parent_item == page)
            x70_menu_nodes[i].index_0 = root;
}

void x70_menu_page_roots_sync(void)
{
    unsigned int slot;
    struct x70_menu_node *cursor = READ(menu_cursor.node_0);
    for (slot = 0; slot < X70_MENU_PAGE_SLOT_COUNT; ++slot) {
        unsigned int owner = READ(owners[slot]);
        struct x70_menu_node *node;
        if (!owner) continue;
        --owner;
        node = &x70_menu_nodes[owner];
        if (READ(menu_cursor.active_1368) && cursor == node &&
            READ(menu_cursor.start_8) < x70_menu_page_count[owner]) {
            saved_keys[owner] = node->children_18[READ(menu_cursor.start_8)].key;
            have_saved_key[owner] = 1;
        }
        if (on_active_path(node, 0)) continue;
        /* Release only our own pointer. A foreign replacement remains owned
         * by its writer, even after our logical page leaves the active path. */
        if (READ(menu_tree_roots[roots[slot]]) == node &&
            x70_stock_store(&menu_tree_roots[roots[slot]], 0)) {
            x70_menu_status |= 4;
            return;
        }
        WRITE(owners[slot], 0);
        set_page_index(owner, node->parent_14 ? node->parent_14->index_0 : 0);
    }
}

static int is_page_node(const struct x70_menu_node *node)
{
    unsigned int offset = (unsigned int)node - (unsigned int)x70_menu_nodes;
    return offset < sizeof x70_menu_nodes && x70_menu_page_slot_root((unsigned int)node->index_0);
}

/* The open menu's cursor is on a card page or one of its popups. */
int x70_menu_page_roots_cursor_leased(void)
{
    const struct x70_menu_node *node = READ(menu_cursor.node_0);
    return READ(menu_cursor.active_1368) && node && is_page_node(node);
}

/* A menu closed by a key other than BACK (a shutter half-press, PLAYBACK)
 * keeps its cursor. Stock reopens MENU at the tab list with the remembered
 * row whatever page was open (dispatch 1 with saved_fd0): AF MODE under
 * AF/MF SETTING, PHOTOMETRY's popup and SOUND SET-UP all reopen at the
 * SHOOTING MENU list. Left on a card or a card's popup, the closed cursor
 * names a leased root (0xa1...) that stock's scene switch does not know, so
 * its UI machine stays in the menu: the next MENU press runs stock's in-menu
 * OK (a 0x11 ascent) on the closed menu, which draws the card as a bare
 * popout with no row labels or title and no active cursor. Ascend the closed
 * cursor, as stock's 0x11 does, to the stock list the cards opened from. Its
 * row was saved when the cursor descended, so the report and the reopened
 * menu name the opener row, as for a stock page. Returns the root left, or
 * -1 when the cursor stays. */
int x70_menu_page_roots_leave_closed(void)
{
    struct x70_menu_node *node = READ(menu_cursor.node_0);
    int depth = READ(menu_cursor.depth_1360), root;
    if (READ(menu_cursor.active_1368) || !node || !is_page_node(node)) return -1;
    root = node->index_0;
    while (node && depth > 1 && is_page_node(node)) {
        node = node->parent_14;
        --depth;
    }
    if (!node || is_page_node(node) || depth < 1 || depth >= 10) {
        x70_menu_status |= 16;
        return -1;
    }
    WRITE(menu_cursor.node_0, node);
    WRITE(menu_cursor.value_4, node->value_20);
    WRITE(menu_cursor.depth_1360, depth);
    WRITE(menu_cursor.start_8, menu_cursor.history_12c0[depth].start);
    WRITE(menu_cursor.filtered_c, menu_cursor.history_12c0[depth].filtered);
    WRITE(menu_cursor.value_10, menu_cursor.history_12c0[depth].value_8);
    WRITE(menu_cursor.value_14, menu_cursor.history_12c0[depth].value_c);
    return root;
}

/* The stock list a close over a card completes as: the closed cursor's
 * nearest stock ancestor (the list the cards opened from), else the SHOOTING
 * MENU (1). Stock knows no leased root in ui_handle_option_action, so a close
 * named after one would never complete and POWER OFF would wait for ever
 * (README.md, "POWER OFF with a card page open"). */
int x70_menu_page_roots_stock_list(void)
{
    const struct x70_menu_node *node = READ(menu_cursor.node_0);
    unsigned int hops = 0;
    while (node && is_page_node(node) && hops++ < 10) node = node->parent_14;
    if (!node || is_page_node(node) || node->index_0 <= 0 || node->index_0 >= 188) return 1;
    return node->index_0;
}

int x70_menu_page_root_acquire(unsigned int index)
{
    unsigned int slot;
    struct x70_menu_node *node = &x70_menu_nodes[index];
    x70_menu_page_roots_sync();
    for (slot = 0; slot < X70_MENU_PAGE_SLOT_COUNT; ++slot) {
        int root = roots[slot];
        if (!page_root_allowed(index, root)) continue;
        if (READ(owners[slot]) == index + 1) return root;
        if (READ(owners[slot]) || READ(menu_tree_roots[root]) || on_active_path(0, root)) continue;
        if (x70_stock_store(&menu_tree_roots[root], (unsigned int)node)) {
            x70_menu_status |= 4;
            return -1;
        }
        set_page_index(index, root);
        WRITE(menu_cursor.saved_fd0[root], have_saved_key[index] ? saved_keys[index] :
              node->children_18[0].key);
        WRITE(owners[slot], index + 1);
        return root;
    }
    return -1;
}
