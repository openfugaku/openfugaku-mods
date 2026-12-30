#ifndef FM_MENU_STOCK_H
#define FM_MENU_STOCK_H

#include <stdbool.h>

#include "fm_menu_shadow_page.h"
#include "fm_menu_nodes.h"

struct fm_menu_node *FM_MenuStock_playbackMenu(void);
struct fm_menu_node *FM_MenuStock_connectionMenu(unsigned int page);
unsigned int FM_MenuStock_cursorRow(void);
int FM_MenuStock_selectedKey(void);
unsigned int FM_MenuStock_publishCaptions(const uint16_t *const *captions, size_t count);

/* Append rows in a caller-owned copy of the stock page. */
struct fm_menu_node *FM_MenuStock_copyPage(struct fm_menu_node *page, unsigned char *arena,
                                          size_t capacity, const struct fm_menu_row *rows,
                                          const void *records, unsigned int count);

extern const struct fm_menu_page_layout FM_MenuStock_attachment;
struct fm_menu_node *FM_MenuStock_lookup(int index);
/* Runs on the first registry lookup until configuration succeeds. */
int FM_MenuStock_configure(void);
/* Configure now with another function, under the same guard (registry.c). */
int FM_MenuStock_configureWith(int (*configure)(void));
struct fm_menu_shadow *FM_MenuStock_shadow(void);
struct fm_menu_nodes *FM_MenuStock_nodes(void);
extern unsigned int FM_MenuStock_configured;
struct fm_menu_node *FM_MenuStock_page(void);
void FM_MenuStock_setPage(struct fm_menu_node *page);

/* One body's additions to its stock menu, such as a feature's copy of a
 * stock picker. A body's binding registers its record at FM_BootSettings;
 * each hook may be null. */
struct FM_MenuStockExtension {
    /* The cursor enters node from active; return the node to enter. */
    struct fm_menu_node *(*enter)(struct fm_menu_node *node, const struct fm_menu_node *active,
                                  const struct fm_menu_row *siblings);
    /* Map a node about to be stored in the active cursor. */
    struct fm_menu_node *(*cursor)(struct fm_menu_node *node);
    /* Return the stock identity of a copied tab for the root's child scan. */
    const struct fm_menu_node *(*tab_identity)(const struct fm_menu_node *node);
    /* The registry answers node while active is the cursor; return the node to answer. */
    struct fm_menu_node *(*map)(struct fm_menu_node *node, const struct fm_menu_node *active);
    /* Resolve an extension-owned index, or return null. */
    struct fm_menu_node *(*lookup)(int index, const struct fm_menu_node *active);
    /* A draw reader looks index up and the registry answers registered. */
    struct fm_menu_node *(*draw)(int index, struct fm_menu_node *registered,
                                 const struct fm_menu_node *active);
    /* List metadata a draw reader asks for by index and setting, or null. */
    const struct fm_menu_node *(*list_info)(int index, int setting);
    /* Recognize the active print row and supply its transport. */
    bool (*print_route)(const struct fm_menu_node *active, int *transport);
    /* The cursor is about to leave list: confirmed when stock keeps what is
     * highlighted, not when it puts the old value back. Stock has not acted yet. */
    void (*list_left)(const struct fm_menu_node *list, bool confirmed);
};
/* False when the extension table is full. */
bool FM_MenuStock_extend(const struct FM_MenuStockExtension *extension);
/* Tell every extension that list is being left. The choice binding calls it. */
void FM_MenuStock_listLeft(const struct fm_menu_node *list, bool confirmed);
/* Registry lookups for the draw readers a body's binding redirects. */
struct fm_menu_node *FM_MenuStock_drawLookup(int index);
const struct fm_menu_node *FM_MenuStock_listInfoLookup(int index, int setting);

#endif
