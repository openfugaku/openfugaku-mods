#include "api.h"
#include "x70mod.h"
#include "navigation.h"
#include "fm_menu_nodes.h"
#include "position.h"
#include "menu_xp5_registry_target.generated.h"

struct menu_registry_row {
    int index;
    int reserved;
    struct fm_menu_node *node;
};
extern const struct menu_registry_row menu_registry[];

const struct fm_menu_page_layout FM_MenuStock_attachment = {
    .tab_key = MENU_XP5_REGISTRY_MENU_FUJIMOD_TAB_KEY,
    .page_key = MENU_XP5_REGISTRY_MENU_PAGE_KEY,
    .row_key = MENU_XP5_REGISTRY_MENU_IDENTITY_KEY,
    .template_index = MENU_XP5_REGISTRY_MENU_PAGE_TEMPLATE,
};

static _Alignas(16) unsigned char arena[3072];
static struct fm_menu_shadow shadow = {.arena = arena, .capacity = sizeof arena};
static struct fm_menu_nodes nodes;
static unsigned int configuring;
unsigned int FM_MenuStock_configured;
/* TEARDOWN closed the registry: it answers with stock's nodes only. */
static unsigned int closed, configured_at_close;

struct fm_menu_node *FM_MenuStock_copyPage(struct fm_menu_node *page, unsigned char *storage,
                                          size_t capacity, const struct fm_menu_row *rows,
                                          const void *records, unsigned int count)
{
    struct fm_menu_shadow copy = {.arena = storage, .capacity = capacity};
    if (fm_menu_shadow_append(&copy, page, rows, records, count))
        return NULL;
    return copy.copy[0];
}

struct fm_menu_shadow *FM_MenuStock_shadow(void)
{
    return &shadow;
}

struct fm_menu_nodes *FM_MenuStock_nodes(void)
{
    return &nodes;
}

struct fm_menu_node *FM_MenuStock_page(void)
{
    return nodes.count ? nodes.entries[0].page : 0;
}

struct fm_menu_node *FM_MenuStock_lookupChoice(int index, struct fm_menu_node *active)
    __attribute__((weak));

/* Register the page a mod owns. With one page registered this is the earlier
 * `page = node;` singleton; the table keeps it as entries[0]. Registration
 * past capacity is refused, never overwritten. */
void FM_MenuStock_setPage(struct fm_menu_node *node)
{
    if (fm_menu_nodes_find_owned(&nodes, node))
        return;
    fm_menu_nodes_add(&nodes, shadow.stock[0], node);
}

struct fm_menu_node *FM_MenuStock_lookup(int index)
{
    for (const struct menu_registry_row *row = menu_registry; row->node; ++row)
        if (row->index == index)
            return row->node;
    return 0;
}

#ifdef MENU_XP5_REGISTRY_MENU_PROJECTION_TAB_KEY
/* More ways into the registered page, one per further stock root the target
 * names: the movie menu, the playback menu. One tab under each gets a row for
 * the page. The row opens a page node of its own, whose parent is that tab,
 * with the rows and records of the first page, so every page opens the same
 * lists. Each tab has its own shadow path: root, tab, the tab's rows and their
 * records, each with one added entry. */
enum { FURTHER_ROOTS = MENU_XP5_REGISTRY_MENU_PROJECTION_ROOTS_COUNT };
static struct further_page {
    _Alignas(16) unsigned char arena[4096];
    struct fm_menu_shadow shadow;
    struct fm_menu_shadow_page page;
    /* Set after the page is complete; lookups leave the root stock before. */
    unsigned int ready;
} further[FURTHER_ROOTS];
static unsigned int further_built;

/* One attempt, once the first page exists: a tree that does not match leaves
 * its root stock. */
static void build_further(void)
{
    struct fm_menu_page_layout attachment = FM_MenuStock_attachment;
    struct fm_menu_node *first = FM_MenuStock_page();

    if (!first || __atomic_exchange_n(&further_built, 1u, __ATOMIC_ACQUIRE))
        return;
    attachment.tab_key = MENU_XP5_REGISTRY_MENU_PROJECTION_TAB_KEY;
    const struct fm_menu_node *layout = FM_MenuStock_lookup(attachment.template_index);
    const uint32_t *record = (const uint32_t *)first->records;
    for (unsigned int i = 0; layout && i < FURTHER_ROOTS; ++i) {
        struct further_page *way = &further[i];
        struct fm_menu_node *root = FM_MenuStock_lookup((int)MENU_XP5_REGISTRY_MENU_PROJECTION_ROOTS[i]);
        way->shadow = (struct fm_menu_shadow){.arena = way->arena, .capacity = sizeof way->arena};
        if (!root || FM_MenuShadow_attachPage(&way->shadow, &way->page, root, layout, &attachment,
                                              record[0], record[4]))
            continue;
        way->page.node.children = first->children;
        way->page.node.records = first->records;
        /* The registry closes a list under a registered page with Back. */
        fm_menu_nodes_add(&nodes, way->shadow.stock[0], &way->page.node);
        __atomic_store_n(&way->ready, 1u, __ATOMIC_RELEASE);
    }
}
#endif

static const struct FM_MenuStockExtension *extensions[8];
static unsigned int extension_count;

bool FM_MenuStock_extend(const struct FM_MenuStockExtension *extension)
{
    unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_RELAXED);
    if (!extension || count == sizeof extensions / sizeof *extensions ||
        __atomic_load_n(&closed, __ATOMIC_ACQUIRE))
        return false;
    extensions[count] = extension;
    __atomic_store_n(&extension_count, count + 1, __ATOMIC_RELEASE);
    return true;
}

static unsigned int extensions_ready(void)
{
    return __atomic_load_n(&closed, __ATOMIC_ACQUIRE)
        ? 0 : __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
}

int FM_MenuStock_close(void)
{
    /* Kept while closed: no later lookup configures again. */
    if (__atomic_exchange_n(&configuring, 1u, __ATOMIC_ACQUIRE))
        return 0;
    configured_at_close = __atomic_load_n(&FM_MenuStock_configured, __ATOMIC_RELAXED);
    __atomic_store_n(&closed, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&FM_MenuStock_configured, 0u, __ATOMIC_RELEASE);
    return 1;
}

void FM_MenuStock_reopen(void)
{
    __atomic_store_n(&FM_MenuStock_configured, configured_at_close, __ATOMIC_RELEASE);
    __atomic_store_n(&closed, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&configuring, 0u, __ATOMIC_RELEASE);
}

bool FM_MenuStock_printRoute(const struct fm_menu_node *active, int *transport)
{
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i)
        if (extensions[i]->print_route && extensions[i]->print_route(active, transport))
            return true;
    return false;
}

void FM_MenuStock_listLeft(const struct fm_menu_node *list, bool confirmed)
{
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i)
        if (extensions[i]->list_left)
            extensions[i]->list_left(list, confirmed);
}

static struct fm_menu_node *map_shadow(struct fm_menu_node *node)
{
#ifdef MENU_XP5_REGISTRY_MENU_PROJECTION_TAB_KEY
    for (unsigned int i = 0; i < FURTHER_ROOTS; ++i)
        if (__atomic_load_n(&further[i].ready, __ATOMIC_ACQUIRE))
            node = fm_menu_shadow_map(&further[i].shadow, node);
#endif
    return __atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE)
        ? fm_menu_shadow_map(&shadow, node) : node;
}

struct fm_menu_node *FM_MenuStock_mapCursor(struct fm_menu_node *node)
{
    node = map_shadow(node);
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i)
        if (extensions[i]->cursor)
            node = extensions[i]->cursor(node);
    return node;
}

const struct fm_menu_node *FM_MenuStock_tabIdentity(const struct fm_menu_node *node)
{
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i)
        if (extensions[i]->tab_identity)
            node = extensions[i]->tab_identity(node);
    return node;
}

struct fm_menu_node *FM_MenuStock_enterPicker(struct fm_menu_node *node,
                                               const struct fm_menu_row *siblings)
{
    node = FM_MenuStock_mapCursor(node);
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i) {
        if (!extensions[i]->enter)
            continue;
        struct fm_menu_node *entered = extensions[i]->enter(node, menu_cursor, siblings);
        if (entered != node)
            return entered;
    }
    return node;
}

static struct fm_menu_node *lookup(int index, struct fm_menu_node *active)
{
    if (!__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE) &&
        !__atomic_exchange_n(&configuring, 1u, __ATOMIC_ACQUIRE)) {
        if (!__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_RELAXED) && FM_MenuPosition_hold() &&
            !FM_MenuStock_configure())
            __atomic_store_n(&FM_MenuStock_configured, 1u, __ATOMIC_RELEASE);
        __atomic_store_n(&configuring, 0u, __ATOMIC_RELEASE);
    }
    if (__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE)) {
        if (FM_MenuStock_lookupChoice) {
            struct fm_menu_node *choice = FM_MenuStock_lookupChoice(index, active);
            if (choice)
                return choice;
        }
        for (unsigned int i = 0; i < nodes.count; ++i) {
            struct fm_menu_node *page = nodes.entries[i].page;
            if (index == page->index && (active == page || fm_menu_shadow_owns(&shadow, active)))
                return page;
        }
#ifdef MENU_XP5_REGISTRY_MENU_PROJECTION_TAB_KEY
        /* Every page carries the template's index, so only a further root's
         * path and page answer with that root's page. */
        build_further();
        for (unsigned int i = 0; i < FURTHER_ROOTS; ++i) {
            struct further_page *way = &further[i];
            if (__atomic_load_n(&way->ready, __ATOMIC_ACQUIRE) && index == way->page.node.index &&
                (active == &way->page.node || fm_menu_shadow_owns(&way->shadow, active)))
                return &way->page.node;
        }
#endif
    }
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i) {
        if (extensions[i]->lookup) {
            struct fm_menu_node *owned = extensions[i]->lookup(index, active);
            if (owned)
                return owned;
        }
    }
    struct fm_menu_node *node = map_shadow(FM_MenuStock_lookup(index));
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i)
        if (extensions[i]->map)
            node = extensions[i]->map(node, active);
    return node;
}
struct fm_menu_node *menu_registry_lookup(int index)
{
    return lookup(index, menu_cursor);
}
FM_OVERRIDE(menu_registry_lookup);

struct fm_menu_node *FM_MenuStock_drawLookup(int index)
{
    struct fm_menu_node *active = menu_cursor;
    struct fm_menu_node *registered = menu_registry_lookup(index);
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i) {
        if (!extensions[i]->draw)
            continue;
        struct fm_menu_node *drawn = extensions[i]->draw(index, registered, active);
        if (drawn != registered) {
            registered = drawn;
            break;
        }
    }
    return registered;
}

const struct fm_menu_node *FM_MenuStock_listInfoLookup(int index, int setting)
{
    for (unsigned int i = 0, count = extensions_ready(); i < count; ++i) {
        if (!extensions[i]->list_info)
            continue;
        const struct fm_menu_node *node = extensions[i]->list_info(index, setting);
        if (node)
            return node;
    }
    return FM_MenuStock_drawLookup(index);
}

static void FM_MenuStock_cancelList(int action, int reason)
{
    /* Stock Back closes setting-10 lists. The attached list has a parent. */
    if (__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE)) {
        struct fm_menu_node *active = menu_cursor;
        for (unsigned int i = 0; active && i < nodes.count; ++i) {
            struct fm_menu_node *page = nodes.entries[i].page;
            if (active == page ||
                (FM_MenuStock_lookupChoice &&
                 FM_MenuStock_lookupChoice(page->index, active) == active)) {
                action = 0x17;
                break;
            }
        }
    }
    menu_submit_action(action, reason);
}
/* Which menu_submit_action call closes a setting-10 list differs by body. */
FM_HOOK_CALL(menu_cancel_action, menu_submit_action, MENU_XP5_REGISTRY_MENU_CANCEL_SUBMIT_CALL,
              FM_MenuStock_cancelList);

/* Configure now with `configure` in place of FM_MenuStock_configure, under
 * the first lookup's guard: a mod that must choose what stock's FUJIMOD
 * page shows (Focalized UI keeps the projection, with MENU STYLE, whatever
 * else is linked) calls this before stock's first lookup. 0 when this call
 * configured, 1 when stock is configured already, -1 while a configuration
 * runs, else the configure function's failure (the first lookup then
 * configures as before). */
static int configure_with(int (*configure)(void))
{
    int result;
    if (__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE))
        return 1;
    if (__atomic_exchange_n(&configuring, 1u, __ATOMIC_ACQUIRE))
        return -1;
    result = __atomic_load_n(&FM_MenuStock_configured, __ATOMIC_RELAXED) ? 1
        : FM_MenuPosition_hold() ? configure() : -1;
    if (!result)
        __atomic_store_n(&FM_MenuStock_configured, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&configuring, 0u, __ATOMIC_RELEASE);
    return result;
}

/* Through a static function: the compiler then lays this file's variables
 * out as before, so a build that does not call it is unchanged. */
int FM_MenuStock_configureWith(int (*configure)(void))
{
    return configure_with(configure);
}
