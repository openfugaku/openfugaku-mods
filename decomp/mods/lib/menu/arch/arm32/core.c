/* lib/menu: Item tables, bindings, tree/node construction and status. */
#include "internal.h"
#include "native_state_target.h"
#include "x70_resource_pool.h"
#include "ui/record/frame_policy.h"

/* Host-only walkthrough inspection ABI. No guest storage or execution. */
const unsigned int x70_menu_walkthrough_contract[]
__attribute__((used, aligned(4), section(".x70mod.menu_walkthrough_layout"))) = {
    0x7857544du, 1, sizeof(struct x70_menu_item),
    __builtin_offsetof(struct x70_menu_item, parent),
    __builtin_offsetof(struct x70_menu_item, parent_item),
    __builtin_offsetof(struct x70_menu_item, label),
    __builtin_offsetof(struct x70_menu_item, key),
    __builtin_offsetof(struct x70_menu_item, page),
    __builtin_offsetof(struct x70_menu_item, open_page),
    __builtin_offsetof(struct x70_menu_item, event),
    __builtin_offsetof(struct x70_menu_item, input),
    __builtin_offsetof(struct x70_menu_item, activate),
    __builtin_offsetof(struct x70_menu_item, fn_action),
    __builtin_offsetof(struct x70_menu_item, q_assignable),
    sizeof(struct x70_menu_node),
    __builtin_offsetof(struct x70_menu_cursor, active_1368),
    __builtin_offsetof(struct x70_mod_setting_binding, setting) +
        __builtin_offsetof(struct x70_mod_setting, id)
};

/* Read by the UI and overlay tasks: uncached. */
X70_SHARED struct x70_menu_node x70_menu_nodes[MAX_ITEMS];
/* Only pages and legacy event screens own row tables here. The discovery
 * link counts their linked/declared rows and reserves this uncached block.
 * Choice/value tables are owned by values.c. */
extern unsigned char __x70_menu_rows_start[];
struct row_table { unsigned int offset, count; };
extern const struct row_table __x70_menu_row_tables[];
const unsigned int x70_menu_rows_contract[]
__attribute__((used, aligned(4), section(".x70mod.menu_rows_layout"))) = {
    X70_MENU_ROWS_LAYOUT_MAGIC, 1, sizeof(struct x70_menu_item),
    sizeof(struct x70_menu_child), sizeof(struct x70_menu_record), sizeof(void *),
    __builtin_offsetof(struct x70_menu_item, parent_item),
    __builtin_offsetof(struct x70_menu_item, page),
    __builtin_offsetof(struct x70_menu_item, event),
    __builtin_offsetof(struct x70_menu_item, rows), MAX_ROWS
};
const unsigned int x70_menu_bindings_contract[]
__attribute__((used, aligned(4), section(".x70mod.menu_bindings_layout"))) = {
    X70_MENU_BINDINGS_LAYOUT_MAGIC, 2, sizeof(struct x70_menu_item),
    __builtin_offsetof(struct x70_menu_item, parent),
    __builtin_offsetof(struct x70_menu_item, replace_stock),
    __builtin_offsetof(struct x70_menu_binding, node),
    __builtin_offsetof(struct x70_menu_binding, capacity),
    __builtin_offsetof(struct x70_menu_item, tree_node)
};
X70_SHARED const struct x70_menu_item *x70_menu_items[MAX_ITEMS];
X70_SHARED struct x70_menu_binding *x70_menu_item_binding[MAX_ITEMS];
X70_SHARED unsigned int x70_menu_item_count;
/* Linked declaration ordinal -> registered node index plus one. Zero means
 * not built; aliases continue to resolve their target declaration. */
X70_SHARED static unsigned int item_indices[MAX_ITEMS];
X70_SHARED struct x70_menu_binding *x70_menu_bindings[MAX_BINDINGS];
X70_SHARED unsigned int x70_menu_binding_count;
X70_SHARED unsigned int x70_menu_status;
static unsigned int item_rows(const struct x70_menu_item *item)
{
    unsigned int rows = item->event ? item->rows : x70_menu_internal_choice_count(item);
    return rows;
}

void (*x70_menu_icon_style)(int x0, int y0, int x1, int y1, int selected, int knockout);
/* The values adapter supplies logical indices once enabled. Retain the
 * legacy index only for builds which do not link that optional adapter. */
extern int x70_menu_choice_index(const struct x70_menu_item *) __attribute__((weak));
static int choice_index(const struct x70_menu_item *item)
{
    if (x70_menu_choice_index) return x70_menu_choice_index(item);
    return x70_menu_internal_active_item() == item ? (int)READ(menu_cursor.start_8) : -1;
}
void x70_menu_icon_fill(int x0, int y0, int x1, int y1, int selected, int knockout)
{
    void (*style)(int, int, int, int, int, int) = x70_menu_icon_style;
    if (style) { style(x0, y0, x1, y1, selected, knockout); return; }
    overlay_fill_pixel_rectangle(x0, y0, x1, y1, X70_MENU_BANK,
        knockout ? (selected ? 7 : 0x6a) : (selected ? 0 : 0x6c), 255);
}
static void prepare_icon(const struct x70_bitmap_resource *resource)
{
    struct x70_bitmap_rect_icon *icon = (struct x70_bitmap_rect_icon *)resource;
    const struct x70_menu_item *item = icon->owner;
    int selected;
    if (icon->fixed && icon->ready) return;
    selected = icon->index < 0 ? READ(menu_cursor.active_1368) &&
        x70_menu_row_item(READ(menu_cursor.node_0), READ(menu_cursor.start_8)) == item :
        choice_index(item) == icon->index;
    if (x70_bitmap_rect_begin(icon, icon->index < 0 ? X70MOD_MENU_CALLBACK_ICONS_ROW_X : 0, 0)) {
        x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return;
    }
    if (icon->index < 0) FM_LOG_VOID(item,item->icon,Callback_Draw,selected,0,item->icon(X70MOD_MENU_CALLBACK_ICONS_ROW_Y, selected));
    else FM_LOG_VOID(item,item->choice_icon,Callback_Draw,icon->index,0,item->choice_icon(item, (unsigned int)icon->index, 0, 0, selected));
    if (x70_bitmap_rect_end() || icon->error) {
        x70_menu_status |= 16;
        FM_LOG(Framework_Error, item, 16, 0);
    }
}
unsigned int x70_menu_item_bitmap(const struct x70_menu_item *item)
{
    const struct x70_menu_artwork *art = x70_menu_artwork_find(item, -1, X70_MENU_ICON);
    if (art) return art->resource;
    if (item->icon_resource_fn) return item->icon_resource_fn(item);
    if (item->icon_resource) return item->icon_resource;
    if (!item->icon) return 0;
    if (!item->icon_bitmaps || item->icon_bitmaps->count != 1 ||
        !item->icon_bitmaps->rectangles || !item->icon_bitmaps->icons || !item->icon_bitmaps->data) {
        x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0;
    }
    x70_bitmap_rect_bind(item->icon_bitmaps, 0, item, -1,
        X70MOD_MENU_CALLBACK_ICONS_ROW_WIDTH, X70MOD_MENU_CALLBACK_ICONS_ROW_HEIGHT, prepare_icon);
    return X70_RESOURCE_ID(item->icon_bitmaps->icons[0].bitmap);
}
unsigned int x70_menu_choice_bitmap(const struct x70_menu_item *item, unsigned int index)
{
    const struct x70_menu_artwork *art = x70_menu_artwork_find(item, index, X70_MENU_ICON);
    if (art) return art->resource;
    if (!item->choice_icon) return 0;
    if (!item->choice_bitmaps || !item->choice_bitmaps->rectangles ||
        !item->choice_bitmaps->icons || !item->choice_bitmaps->data ||
        item->choice_bitmaps->count != x70_menu_choice_capacity(item) || index >= item->choice_bitmaps->count) {
        x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0;
    }
    x70_bitmap_rect_bind(item->choice_bitmaps, index, item, (int)index,
        X70MOD_MENU_CALLBACK_ICONS_CHOICE_WIDTH, X70MOD_MENU_CALLBACK_ICONS_CHOICE_HEIGHT, prepare_icon);
    return X70_RESOURCE_ID(item->choice_bitmaps->icons[index].bitmap);
}

/* A row of a binding whose stock rows have no icon column. */
static int plain_row(const struct x70_menu_item *item)
{
    int index = x70_menu_internal_item_index(item);
    return index >= 0 && x70_menu_item_binding[index] &&
        (x70_menu_item_binding[index]->plain_rows || x70_menu_item_binding[index]->plain_labels);
}

/* A plain_labels list's first stock label, whose width its mod labels take.
 * Only the id: rows are bound before the overlays that measure it load. */
static unsigned int fit_label(const struct x70_menu_item *item)
{
    int index = x70_menu_internal_item_index(item);
    const struct x70_menu_binding *binding = index >= 0 ? x70_menu_item_binding[index] : 0;
    return binding && binding->plain_labels ? (unsigned int)binding->stock_records[0].word[0] : 0;
}

/* Stock-drawn text (lib/resources): mod list rows and static choice values
 * name text resources from this pool in their records, so stock's menu
 * tree draws their labels, values and popup names itself (its column, font,
 * palette, order and pane animation, inside a menu theme's scope). Ids are
 * the entries' addresses in the mod region (cached .bss). */
/* mod.py reads this compiler-produced layout in an INFO (not loaded)
 * section, counts the actual linked declarations, then reserves exactly
 * that many entries in BSS. No target offsets are guessed by the host. */
const unsigned int x70_menu_text_contract[] __attribute__((used, aligned(4), section(".x70mod.menu_text_layout"))) = {
    X70_TEXT_POOL_LAYOUT_MAGIC, 3, sizeof(struct x70_menu_item), sizeof(struct x70_text_pool_entry),
    __builtin_offsetof(struct x70_menu_item, label),
    __builtin_offsetof(struct x70_menu_item, choices),
    __builtin_offsetof(struct x70_menu_item, dynamic_choices),
    __builtin_offsetof(struct x70_menu_item, choice_capacity),
    __builtin_offsetof(struct x70_menu_item, open_page),
    __builtin_offsetof(struct x70_menu_item, event),
    sizeof(struct x70_setting_choice), __builtin_offsetof(struct x70_setting_choice, name), MAX_CHOICES,
    __builtin_offsetof(struct x70_menu_item, choice_values),
    __builtin_offsetof(struct x70_menu_item, page)
};
extern struct x70_text_pool_entry __x70_menu_text_start[], __x70_menu_text_end[];
extern const unsigned char __x70_menu_text_count[];
extern const unsigned int __x70_menu_choice_limits[];
static void build_text(const struct x70_text_pool_entry *entry, struct x70_text_resource *resource);
static struct x70_text_pool text_pool = { __x70_menu_text_start, (unsigned int)__x70_menu_text_count, 0, build_text, 0 };
unsigned int x70_menu_choice_capacity(const struct x70_menu_item *item)
{
    unsigned int address = (unsigned int)item;
    if (address < (unsigned int)__x70_menu_items_start || address >= (unsigned int)__x70_menu_items_end ||
        (address - (unsigned int)__x70_menu_items_start) % sizeof *item) return 0;
    return __x70_menu_choice_limits[(address - (unsigned int)__x70_menu_items_start) / sizeof *item];
}
static const char *pool_text(const struct x70_text_resource *resource)
{
    const struct x70_menu_item *item = x70_text_pool_owner(resource);
    int choice = x70_text_pool_index(resource);
    return choice < 0 ? (item->label_text ? item->label_text(item) : item->label) : x70_menu_internal_choice_name(item, (unsigned int)choice);
}
static int pool_dimmed(const struct x70_text_resource *resource)
{
    const struct x70_menu_item *item = x70_text_pool_owner(resource);
    int choice = x70_text_pool_index(resource);
    return choice >= 0 && choice != choice_index(item) &&
           !x70_menu_internal_choice_allowed(item, (unsigned int)choice);
}
/* The pool keeps (item, choice, indent, icon) per id; each read builds the
 * record stock draws from the item as it is now. */
static void build_text(const struct x70_text_pool_entry *entry, struct x70_text_resource *resource)
{
    const struct x70_menu_item *item = entry->owner;
    int choice = entry->index;
    resource->text_fn = pool_text;
    resource->icon = choice < 0 ? x70_menu_item_bitmap(item) : x70_menu_choice_bitmap(item, (unsigned int)choice);
    if (!resource->icon && entry->variant == X70_MENU_TEXT_ICON_RESOURCE) resource->icon = item->icon_resource;
    resource->indent = entry->indent;
    resource->row_label = choice < 0 ?
        (item->parent_item && item->parent_item->page ?
         (item->parent_item->page->plain_rows ? X70_TEXT_ROW_CARD_PLAIN : X70_TEXT_ROW_CARD) :
         plain_row(item) ? X70_TEXT_ROW_PLAIN : X70_TEXT_ROW_LIST) : 0;
    /* A list with no icon column draws its labels at the row's x: an icon
     * there would cover the label (RAW CONVERSION). */
    if (resource->row_label == X70_TEXT_ROW_PLAIN) resource->icon = 0;
    resource->dimmed = choice >= 0 && item->dynamic_choices && item->dynamic_choices->allowed ? pool_dimmed : 0;
    resource->fit_label = choice < 0 ? fit_label(item) : 0;
}
unsigned int x70_menu_internal_text_resource(const struct x70_menu_item *item, int choice, unsigned int icon, int indent)
{
    unsigned int address = (unsigned int)item;
    /* Only linked declarations and declared choice indices can own entries.
     * The link proof reserves every such pair; no runtime overflow fallback. */
    if (address < (unsigned int)__x70_menu_items_start || address >= (unsigned int)__x70_menu_items_end ||
        (address - (unsigned int)__x70_menu_items_start) % sizeof *item ||
        choice < -1 || (choice >= 0 && (unsigned int)choice >= x70_menu_choice_capacity(item)) ||
        icon > X70_MENU_TEXT_ICON_RESOURCE) return 0;
    return x70_text_pool_get(&text_pool, item, choice, indent, icon);
}
unsigned int x70_menu_item_label_resource(const struct x70_menu_item *item)
{
    /* An empty label without label_text leaves the row to its stock
     * resource (an icon-only or stock caption resource). A label_text row
     * is text even with an empty static label: its pool resource reads
     * label_text, so stock-drawn pages show the name, not just the icon. */
    return (item->label && *item->label) || item->label_text ?
        x70_menu_internal_text_resource(item, -1, X70_MENU_TEXT_ICON_NONE, 0) : x70_menu_item_bitmap(item);
}
int x70_menu_internal_item_index(const struct x70_menu_item *item)
{
    unsigned int offset = (unsigned int)item - (unsigned int)__x70_menu_items_start;
    unsigned int ordinal, index;
    if (offset >= (unsigned int)__x70_menu_items_end - (unsigned int)__x70_menu_items_start ||
        offset % sizeof *item) return -1;
    ordinal = offset / sizeof *item;
    index = READ(item_indices[ordinal]);
    return index ? (int)index - 1 : -1;
}

struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{
    if (item && item->open_page) item = item->open_page;
    int index = x70_menu_internal_item_index(item);
    return index < 0 ? 0 : &x70_menu_nodes[index];
}

static unsigned int page_children(const struct x70_menu_item *parent,
                                  const struct x70_menu_item **chosen, unsigned int capacity)
{
    const struct x70_menu_item *item;
    unsigned int n = 0, j;
    for (item = __x70_menu_items_start; item < __x70_menu_items_end; ++item) {
        if (item->parent_item != parent) continue;
        if (item->parent) { x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); continue; }
        for (j = 0; j < n; ++j)
            if (chosen[j]->key == item->key || chosen[j] == item) break;
        if (j < n) { x70_menu_status |= 1; FM_LOG(Framework_Error, item, 1, 0); continue; }
        if (n == capacity) { x70_menu_status |= 2; FM_LOG(Framework_Error, item, 2, 0); continue; }
        for (j = n++; j > 0 && chosen[j - 1]->key > item->key; --j)
            chosen[j] = chosen[j - 1];
        chosen[j] = item;
    }
    return n;
}

/* A declared item is built only when it has something to show: a card page
 * needs a body that lays it out or one buildable row, and a row that opens a
 * page needs that page. A row
 * names its page with parent_item, so this is known from the linked
 * declarations before any node exists. An item that is not built registers
 * nothing and is not an error: an empty container is valid when no mod adds
 * rows to it on this body. */
static int page_has_rows(const struct x70_menu_item *page, unsigned int depth);
static int item_builds(const struct x70_menu_item *item, unsigned int depth)
{
    /* Cycles and nesting past the cursor depth stay with make_item's refusals. */
    if (depth >= 10) return 1;
    if (item->page) return item->page->body || page_has_rows(item, depth);
    if (item->open_page && item->open_page->page) return page_has_rows(item->open_page, depth + 1);
    return 1;
}
static int page_has_rows(const struct x70_menu_item *page, unsigned int depth)
{
    const struct x70_menu_item *item;
    for (item = __x70_menu_items_start; item < __x70_menu_items_end; ++item)
        if (item->parent_item == page && item_builds(item, depth + 1)) return 1;
    return 0;
}


static struct x70_menu_node *make_item(struct x70_menu_binding *binding,
                                      struct x70_menu_node *parent,
                                      const struct x70_menu_item *item)
{
    const struct x70_menu_item **chosen = 0;
    unsigned int index = x70_menu_item_count, rows, i, used = 0;
    struct x70_menu_node *node;
    struct x70_menu_node *ancestor;
    unsigned int depth = 0;
    if (!item_builds(item, 0)) return 0;
    if (item->dynamic_choices && (!item->dynamic_choices->count || !item->dynamic_choices->label ||
        !item->choice_capacity || item->choice_capacity > MAX_CHOICES ||
        item->dynamic_choices->count(item) > item->choice_capacity)) {
        x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0;
    }
    if (item->open_page) {
        const struct x70_menu_item *target = item->open_page;
        int existing = x70_menu_internal_item_index(target);
        if (!target->page || target->parent || target->parent_item || target->open_page) {
            x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0;
        }
        node = existing >= 0 ? &x70_menu_nodes[existing] : make_item(binding, parent, target);
        if (!node) return 0;
        /* The row keeps its own descriptor and value identity. Descent
         * borrows the shared page only for stock's synchronous cursor step. */
        index = x70_menu_item_count;
    }
    for (ancestor = parent; ancestor && depth < 9; ancestor = ancestor->parent_14) ++depth;
    if (depth == 9) { x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0; }
    if (x70_menu_internal_item_index(item) >= 0) { x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0; }
    if (index == MAX_ITEMS) { x70_menu_status |= 4; FM_LOG(Framework_Error, item, 4, 0); return 0; }
    if (item->page) {
        if (!&x70_menu_card_backend) { x70_menu_status |= 8; FM_LOG(Framework_Error, item, 8, 0); return 0; }
        const struct row_table *table = &__x70_menu_row_tables[item - __x70_menu_items_start];
        rows = table->count;
        if (rows > MAX_ROWS) { x70_menu_status |= 2; return 0; }
        /* Reuse the page's declared row-pointer storage during construction.
         * A fixed local array at each recursive level overflows the kernel's
         * small startup stack into its adjacent dispatch interface table. */
        chosen = (void *)(__x70_menu_rows_start + table->offset +
            (rows + 1) * sizeof(struct x70_menu_child) + rows * sizeof(struct x70_menu_record));
        if (page_children(item,chosen,rows) != rows) { x70_menu_status |= 16; return 0; }
    } else {
        rows = item_rows(item);
        if (x70_menu_internal_has_choices(item) && rows > x70_menu_choice_capacity(item)) {
            x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0;
        }
        if (rows > (x70_menu_internal_has_choices(item) ? MAX_CHOICES : MAX_ROWS)) {
            x70_menu_status |= 2; FM_LOG(Framework_Error, item, 2, 0); return 0;
        }
    }
    node = &x70_menu_nodes[index];
    *node = *parent;
    node->id_8 = x70_menu_item_setting(item);
    if (!node->id_8) { x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0; }
    node->parent_14 = parent;
    node->children_18 = 0;
    node->records_1c = 0;
    if (item->page || item->event) {
        const struct row_table *table = &__x70_menu_row_tables[item - __x70_menu_items_start];
        if (rows != table->count) { x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); return 0; }
        node->children_18 = (void *)(__x70_menu_rows_start + table->offset);
        node->records_1c = (void *)(node->children_18 + rows + 1);
        if (item->page) x70_menu_page_rows[index] = (void *)(node->records_1c + rows);
    }
    x70_menu_items[index] = item;
    x70_menu_item_binding[index] = binding;
    x70_menu_item_count = index + 1;
    item_indices[item - __x70_menu_items_start] = index + 1;
    if (item->page) {
        x70_menu_page_openers[index] = item;
        node->value_c = 6;
        node->value_10 = 0;
        for (i = 0; i < rows; ++i) {
            struct x70_menu_node *child = make_item(binding, node, chosen[i]);
            if (!child) continue;
            x70_menu_page_rows[index][used] = chosen[i];
            node->children_18[used].key = chosen[i]->key;
            /* Even a display-only value needs its private setting descriptor
             * for stock's value query; its node has no selectable children. */
            node->children_18[used].node = child;
            /* Stock draws the label (lib/resources), in the card's pane. */
            node->records_1c[used].word[0] = node->records_1c[used].word[1] = (int)x70_menu_item_label_resource(chosen[i]);
            ++used;
        }
        x70_menu_page_count[index] = used;
    } else {
        if (x70_menu_internal_has_choices(item)) node->value_c = parent->value_c;
        /* A choice row of a list takes a stock picker's page (RAW CONVERSION: FILM SIMULATION's) with that
         * page's rows, at most its own: stock fills the page with more films than it shows, and the page
         * stalls the menu with fewer (SMOOTH SKIN EFFECT's three). */
        if (x70_menu_internal_has_choices(item) && parent == binding->node && binding->choice_template) {
            node->value_20 = binding->choice_template->value_20;
            node->value_c = binding->choice_template->value_c < (int)rows ? binding->choice_template->value_c : (int)rows;
        }
        /* Choice/value records belong to the settings module. Custom
         * canvases retain their own stock row metadata. */
        if (item->event) {
            for (i = 0; i < rows; ++i) {
                node->children_18[i].key = item->key + 1 + (int)i;
                node->children_18[i].node = 0;
            }
            used = rows;
        }
    }
    if (node->children_18) {
        node->children_18[used].key = X70_MENU_CHILD_END_KEY;
        node->children_18[used].node = 0;
    }
    return x70_menu_internal_values_build(item, node) ? node : 0;
}

/* Binding's optional display order (struct x70_menu_binding .order): rows
 * whose keys are listed move to the front in that order; the rest keep their
 * relative order after them. Static scratch keeps the copy off the bootstrap
 * stack; bindings are made one at a time during init. A table longer than
 * the scratch is left as composed (status 2). */
#define ORDER_ROWS X70_MENU_ORDER_ROWS
static struct x70_menu_child order_children[ORDER_ROWS];
static struct x70_menu_record order_records[ORDER_ROWS];

static void apply_order(struct x70_menu_binding *binding, unsigned int total)
{
    unsigned char used[ORDER_ROWS];
    unsigned int i, row, out = 0;
    if (!binding->order || !binding->order_count) return;
    if (total > ORDER_ROWS) { x70_menu_status |= 2; return; }
    for (row = 0; row < total; ++row) used[row] = 0;
    for (i = 0; i < binding->order_count; ++i)
        for (row = 0; row < total; ++row)
            if (!used[row] && binding->children[row].key == binding->order[i]) {
                order_children[out] = binding->children[row];
                order_records[out++] = binding->records[row];
                used[row] = 1;
                break;
            }
    for (row = 0; row < total; ++row)
        if (!used[row]) {
            order_children[out] = binding->children[row];
            order_records[out++] = binding->records[row];
        }
    for (row = 0; row < total; ++row) {
        binding->children[row] = order_children[row];
        binding->records[row] = order_records[row];
    }
}

/* Stock can traverse the patched children list before overlay resources load. */
void x70_menu_bind_stock_rows(struct x70_menu_binding *binding)
{
    unsigned int i;
    for (i = 0; i < binding->stock_rows; ++i) {
        binding->children[i] = binding->stock_children[i];
        binding->records[i] = binding->stock_records[i];
    }
    binding->children[i].key = X70_MENU_CHILD_END_KEY;
    binding->children[i].node = 0;
}

/* Stock rows an item replaces. While the item's feature is hidden
 * (lib/features) the stock node and record are back in the row. */
#define REPLACEMENTS 16
static struct replacement {
    struct x70_menu_binding *binding;
    struct x70_menu_node *stock, *item_node;
    const struct x70_menu_item *item;
    struct x70_menu_record stock_record, item_record;
} replacements[REPLACEMENTS];
static unsigned int replacement_count;
static void remember_replacement(struct x70_menu_binding *binding, struct x70_menu_node *stock,
                                 struct x70_menu_node *item_node, const struct x70_menu_item *item,
                                 const struct x70_menu_record *stock_record,
                                 const struct x70_menu_record *item_record)
{
    struct replacement *r;
    if (replacement_count == REPLACEMENTS) { x70_menu_status |= 2; return; }
    r = &replacements[replacement_count++];
    r->binding = binding; r->stock = stock; r->item_node = item_node; r->item = item;
    r->stock_record = *stock_record; r->item_record = *item_record;
}
void x70_menu_features_changed(void)
{
    unsigned int k, row;
    for (k = 0; k < replacement_count; ++k) {
        struct replacement *r = &replacements[k];
        int hidden = !x70_menu_item_shown_by_feature(r->item);
        struct x70_menu_node *from = hidden ? r->item_node : r->stock, *to = hidden ? r->stock : r->item_node;
        for (row = 0; r->binding->children[row].key != X70_MENU_CHILD_END_KEY; ++row)
            if (r->binding->children[row].node == from) {
                r->binding->children[row].node = to;
                r->binding->records[row] = hidden ? r->stock_record : r->item_record;
            }
        x70_menu_internal_values_row(r->item, !hidden);
    }
}

/* Every item that names this binding's node, in key order, appended after
 * the stock rows. Refused items are recorded in x70_menu_status. */
void x70_menu_bind(struct x70_menu_binding *binding)
{
    const struct x70_menu_item *item;
    /* The owned output list is also the sorted construction list. Successful
     * rows compact toward the beginning, never over an unvisited entry. This
     * keeps catalog-sized storage off the firmware's bootstrap stack. */
    const struct x70_menu_item **chosen = binding->items;
    unsigned int i, j, n = 0;
    /* Idempotent: a fixture or second init pass must not add item nodes
     * again. */
    for (i = 0; i < x70_menu_binding_count; ++i)
        if (x70_menu_bindings[i] == binding) return;
    for (i = 0; i < binding->stock_rows; ++i) {
        binding->children[i] = binding->stock_children[i];
        binding->records[i] = binding->stock_records[i];
    }
    for (item = __x70_menu_items_start; item < __x70_menu_items_end; ++item) {
        if (item->parent != binding->node) continue;
        if (item->parent_item) { x70_menu_status |= 16; FM_LOG(Framework_Error, item, 16, 0); continue; }
        /* An empty page takes no capacity: it is not a row of this binding. */
        if (!item_builds(item, 0)) continue;
        for (i = 0; i < binding->stock_rows; ++i)
            if (binding->stock_children[i].key == item->key) break;
        for (j = 0; j < n; ++j)
            if (chosen[j]->key == item->key || chosen[j] == item) break;
        if (item->replace_stock) {
            struct x70_menu_node *node;
            if (i==binding->stock_rows ||
                binding->children[i].node!=binding->stock_children[i].node) {
                x70_menu_status |= 1; FM_LOG(Framework_Error, item, 1, 0); continue;
            }
            node=make_item(binding,binding->node,item);
            if (!node) continue;
            binding->children[i].node=node;
            binding->records[i].word[0]=binding->records[i].word[1]=
                (int)x70_menu_internal_text_resource(item,-1,X70_MENU_TEXT_ICON_RESOURCE,0);
            remember_replacement(binding,binding->stock_children[i].node,node,item,
                                 &binding->stock_records[i],&binding->records[i]);
            /* A feature hidden before binding (the build's defaults, with no
             * saved set to publish) keeps the stock row. */
            if (!x70_menu_item_shown_by_feature(item)) {
                binding->children[i].node=binding->stock_children[i].node;
                binding->records[i]=binding->stock_records[i];
                x70_menu_internal_values_row(item,0);
            }
            continue;
        }
        if (i < binding->stock_rows || j < n) { x70_menu_status |= 1; FM_LOG(Framework_Error, item, 1, 0); continue; }
        if (n == binding->capacity || n == MAX_ITEMS) { x70_menu_status |= 2; FM_LOG(Framework_Error, item, 2, 0); continue; }
        /* Insertion by key: the result does not depend on link order. */
        for (j = n++; j > 0 && chosen[j - 1]->key > item->key; --j)
            chosen[j] = chosen[j - 1];
        chosen[j] = item;
    }
    /* An item's .after names a stock row it follows; it must exist. */
    for (j = 0; j < n; ++j) {
        if (!chosen[j]->after) continue;
        for (i = 0; i < binding->stock_rows; ++i)
            if (binding->stock_children[i].key == chosen[j]->after - 1) break;
        if (i == binding->stock_rows) {
            x70_menu_status |= 1; FM_LOG(Framework_Error, chosen[j], 1, 0);
            for (i = j; i + 1 < n; ++i) chosen[i] = chosen[i + 1];
            --n; --j;
        }
    }
    /* Rows in display order: each stock row, then the items that follow it,
     * then the appended items; all in key order. Nodes are made first; rows
     * are then filled from the end, so a stock row (possibly replaced above)
     * is always read before its slot is overwritten. */
    {
        /* This binding can append at most n nodes. Reserving MAX_ITEMS here
         * consumes most of the kernel's small startup stack before recursive
         * page construction reaches the setup menu. */
        struct x70_menu_node *nodes[n + 1];
        unsigned int made = 0, total, out, row, k;
        int st;
        for (j = 0; j < n; ++j) {
            nodes[j] = make_item(binding, binding->node, chosen[j]);
            if (nodes[j]) ++made;
        }
        total = binding->stock_rows + made;
        out = total;
        for (st = (int)binding->stock_rows; st >= 0; --st) {
            int after = st < (int)binding->stock_rows ? binding->stock_children[st].key + 1 : 0;
            for (k = n; k-- > 0;) {
                if (!nodes[k] || chosen[k]->after != after) continue;
                --out;
                /* The record names the row's text resource (icon_resource
                 * drawn first), so stock draws the label. */
                binding->children[out].key = chosen[k]->key;
                binding->children[out].node = nodes[k];
                binding->records[out].word[0] = binding->records[out].word[1] =
                    (int)x70_menu_internal_text_resource(chosen[k], -1, X70_MENU_TEXT_ICON_RESOURCE, 0);
            }
            if (st < (int)binding->stock_rows) {
                --out;
                if (out != (unsigned int)st) {
                    binding->children[out] = binding->children[st];
                    binding->records[out] = binding->records[st];
                }
            }
        }
        apply_order(binding, total);
        binding->children[total].key = X70_MENU_CHILD_END_KEY;
        binding->children[total].node = 0;
        /* items[] in display order. chosen is binding->items: select each
         * row's item from the entries not yet emitted and swap it, with its
         * node, into the next position. */
        for (row = 0; row < total; ++row)
            for (k = binding->added; k < n; ++k)
                if (nodes[k] && binding->children[row].node == nodes[k]) {
                    const struct x70_menu_item *item = chosen[k];
                    struct x70_menu_node *node = nodes[k];
                    chosen[k] = chosen[binding->added];
                    nodes[k] = nodes[binding->added];
                    chosen[binding->added] = item;
                    nodes[binding->added] = node;
                    ++binding->added;
                    break;
                }
    }
    if (x70_menu_binding_count < MAX_BINDINGS) {
        x70_menu_bindings[x70_menu_binding_count++] = binding;
    } else {
        /* Its rows are in stock's table but no reader could name their
         * records: refuse the image rather than run with half a list. */
        x70_menu_status |= 2;
        FM_LOG(Framework_Error, binding->node, 2, 0);
    }
}

int x70_menu_internal_mode_allowed(const struct x70_menu_binding *binding)
{
    int mode = (*(const volatile int *)FUJIMOD_NATIVE_MODE_ADDRESS);
    return mode >= 0 && mode < 32 && (binding->ui_modes >> mode & 1);
}

int x70_menu_never_visible(const struct x70_menu_item *item)
{
    (void)item;
    return 0;
}

int x70_menu_item_active(const struct x70_menu_item *item)
{
    int index = x70_menu_internal_item_index(item->open_page ? item->open_page : item);
    if (item->open_page && index >= 0 && x70_menu_page_openers[index] != item) return 0;
    return index >= 0 && READ(menu_cursor.node_0) == &x70_menu_nodes[index] &&
           READ(menu_cursor.active_1368) && x70_menu_internal_mode_allowed(x70_menu_item_binding[index]);
}

const struct x70_menu_item *x70_menu_internal_active_item(void)
{
    unsigned int address = (unsigned int)READ(menu_cursor.node_0);
    unsigned int offset = address - (unsigned int)x70_menu_nodes;
    unsigned int index;
    /* Nodes and owners are published at the same index. Aliases reuse the
     * target node; stock nodes never belong to this bounded array. */
    if (!READ(menu_cursor.active_1368) || offset >= sizeof x70_menu_nodes ||
        offset % sizeof x70_menu_nodes[0]) return 0;
    index = offset / sizeof x70_menu_nodes[0];
    if (index >= READ(x70_menu_item_count)) return 0;
    return x70_menu_internal_mode_allowed(x70_menu_item_binding[index]) ? x70_menu_items[index] : 0;
}

/* A popup keeps its parent card. Custom screens retain their own drawing. */
/* Called before the untouched stock prologue of menu_cursor_dispatch_event
 * (menu_hooks.S); -1 delegates to stock. */
/* The mod row under the cursor in a bound parent list, if any. */
const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int row)
{
    unsigned int b, direct;
    /* Registered nodes are the dense array, so a page's row needs no search;
     * a stock node never owns page rows here. */
    direct = (unsigned int)node - (unsigned int)x70_menu_nodes;
    if (node && direct < sizeof x70_menu_nodes &&
        !(direct % sizeof x70_menu_nodes[0])) {
        b = direct / sizeof x70_menu_nodes[0];
        if (b < READ(x70_menu_item_count) && x70_menu_items[b] && x70_menu_items[b]->page)
            return row < READ(x70_menu_page_count[b]) ? x70_menu_page_rows[b][row] : 0;
    }
    for (b = 0; b < READ(x70_menu_binding_count); ++b) {
        const struct x70_menu_binding *binding = x70_menu_bindings[b];
        if (binding->node != node) continue;
        /* A display order (.order), an .after anchor or a replaced stock
         * row puts mod rows anywhere: find the row's node among the item
         * nodes. */
        if (row < binding->stock_rows + binding->added) {
            unsigned int index, offset;
            const struct x70_menu_node *child=binding->children[row].node;
            offset = (unsigned int)child - (unsigned int)x70_menu_nodes;
            if (child && offset < sizeof x70_menu_nodes &&
                !(offset % sizeof x70_menu_nodes[0])) {
                index = offset / sizeof x70_menu_nodes[0];
                if (index < READ(x70_menu_item_count) && x70_menu_items[index])
                    return x70_menu_items[index];
            }
        }
    }
    return 0;
}

int x70_menu_overlay_shows(const struct x70_menu_item *item)
{
    return item && READ(x70_menu_overlay_item) == item;
}

int x70_menu_cursor_active(void)
{
    return READ(menu_cursor.active_1368);
}

int x70_menu_rec_without_active_menu(void)
{
    return FUJIMOD_NATIVE_MODE() == (int)FUJIMOD_NATIVE_REC_MODE && !READ(menu_cursor.active_1368);
}
