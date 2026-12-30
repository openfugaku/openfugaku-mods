/* Stock-selected card pages, their context and native cursor navigation.
 * The two presentation hooks live in the opt-in card-pages backend. */
#include "cards.h"
#include "fm_event_rows.h"
#include "x70mod.h"
#include "x70_bitmaps.h"
#include "x70_item_record.h"
#ifdef X70_MENU_CARDS_SELECTION_FIXTURE
#include "api.h"
#else
#include "internal.h"
#include "menu_text_target.h"
#include "ui/menus/selection_renderer_views.h"
#include "ui/menus/ui_drawing.h"

extern void overlay_set_selection_value_palette(int selected,int status,struct item_019c *item);


void (*x70_menu_style_scope)(int enter);
X70_SHARED unsigned int x70_menu_card_draws; /* native page construction visits */
volatile unsigned int x70_menu_value_backing;

X70_SHARED const struct x70_menu_item **x70_menu_page_rows[MAX_ITEMS];
X70_SHARED unsigned int x70_menu_page_count[MAX_ITEMS];
/* input.c still writes this compatibility storage. Card return uses the
 * captured stock parent scene below; neither field rewrites a packet. */
X70_SHARED unsigned int x70_menu_page_return[MAX_ITEMS];
X70_SHARED const struct x70_menu_item *x70_menu_page_openers[MAX_ITEMS];
X70_SHARED unsigned int x70_menu_last_screen = 0x40e3;
/* The stock parent can be a special popup (EDIT/SAVE uses screen 0x115)
 * whose return command is not the generic page-index switch's fallback.
 * Remember the stock scene, then ask its event-table command to restore it. */
static unsigned int parent_screens[MAX_ITEMS];
/* The stock scene the outermost card opened over; a shutter half-press over
 * a card that opened from the SHOOTING MENU must return to the shooting scene
 * (x70_menu_cards_closed_scene). */
static unsigned int card_origin_screen;
#define MASK_WORDS ((MAX_ROWS + 31) / 32)
static unsigned int visible_masks[MAX_ITEMS][MASK_WORDS];
X70_SHARED static const struct x70_menu_item *choice_redraw_pending;
static void drain_choice_redraw(void);

static struct x70_menu_node *choice_owner_node(const struct x70_menu_item *item)
{
    if (!item || (item->parent && item->parent_item)) return 0;
    if (item->parent) return item->parent;
    if (item->parent_item && item->parent_item->page)
        return x70_menu_item_node(item->parent_item);
    return 0;
}

int x70_menu_redraw_after_choice_close(const struct x70_menu_item *item)
{
    struct x70_menu_node *choice_node, *owner;
    struct x70_menu_binding *binding;
    struct x70_menu_node *cursor;
    int index;
    if (!item || item->page || item->event || item->open_page ||
        !x70_menu_internal_has_choices(item)) return 0;
    index = x70_menu_internal_item_index(item);
    if (index < 0) return 0;
    binding = READ(x70_menu_item_binding[index]);
    choice_node = x70_menu_item_node(item);
    owner = choice_owner_node(item);
    cursor = READ(menu_cursor.node_0);
    if (!binding || !choice_node || !owner || !x70_menu_internal_mode_allowed(binding) ||
        !READ(menu_cursor.active_1368) ||
        (cursor != choice_node &&
         (cursor != owner || x70_menu_row_item(owner, READ(menu_cursor.start_8)) != item)) ||
        READ(x70_menu_close_pending)) return 0;
    if (READ(choice_redraw_pending) && READ(choice_redraw_pending) != item) return 0;
    WRITE(choice_redraw_pending, item);
    /* Apply can arrive after the owner's report snapshot. Give that late
     * callback a UI-queue turn too; an open popup still waits for snapshot. */
    x70_menu_post(drain_choice_redraw);
    return 1;
}

static void drain_choice_redraw(void)
{
    const struct x70_menu_item *item = READ(choice_redraw_pending);
    struct x70_menu_node *cursor, *owner, *choice_node;
    struct x70_menu_binding *binding;
    int index;
    if (!item) return;
    cursor = READ(menu_cursor.node_0);
    if (READ(x70_menu_close_pending) || !READ(menu_cursor.active_1368)) {
        WRITE(choice_redraw_pending, (const struct x70_menu_item *)0);
        return;
    }
    choice_node = x70_menu_item_node(item);
    if (cursor == choice_node) return; /* The popup has not closed yet. */
    index = x70_menu_internal_item_index(item);
    binding = index >= 0 ? READ(x70_menu_item_binding[index]) : 0;
    owner = choice_owner_node(item);
    if (!binding || !owner || !x70_menu_internal_mode_allowed(binding) ||
        cursor != owner || x70_menu_row_item(owner, READ(menu_cursor.start_8)) != item) {
        /* The popup closed somewhere other than its still-selected owner row. */
        WRITE(choice_redraw_pending, (const struct x70_menu_item *)0);
        return;
    }
    WRITE(choice_redraw_pending, (const struct x70_menu_item *)0);
    if (item->parent)
        /* A stock submenu can retain its dimmed, sliding parent pass after
         * a mod choice closes. Replay its scene command, not that pass. */
        ui_notify_record_event(FM_sceneCommand(overlay_current_event_id()), 0);
    else x70_menu_redraw();
}

const struct x70_menu_item *x70_menu_internal_current_page(void)
{
    const struct x70_menu_item *item = x70_menu_internal_active_item();
    if (!item) return 0;
    if (item->page) return item;
    return !item->event && item->parent_item && item->parent_item->page ? item->parent_item : 0;
}

static const struct x70_menu_item *opening_page;
#define PRESENTATION_DEPTH 8u
static const struct x70_menu_item *presented_openers[PRESENTATION_DEPTH];
static const struct x70_menu_item *presented_previous[PRESENTATION_DEPTH];
static const struct x70_menu_item *presented_focus[PRESENTATION_DEPTH];
static unsigned int presented_count, presentation_generation;
X70_SHARED void (*x70_menu_page_presentation_observer)(void);
const struct x70_menu_item *x70_menu_page_opener(void)
{
    if (presented_count) return presented_openers[presented_count - 1];
    const struct x70_menu_item *page = opening_page ? opening_page : x70_menu_internal_current_page();
    int index = page ? x70_menu_internal_item_index(page) : -1;
    return index < 0 ? 0 : x70_menu_page_openers[index];
}

unsigned int x70_menu_page_context(void)
{
    const struct x70_menu_item *opener = x70_menu_page_opener();
    return opener ? opener->context : 0;
}

int x70_menu_page_suspended(void)
{
    extern int x70_canvas_active(void) __attribute__((weak));
    extern int FM_TextEntry_active(void) __attribute__((weak));
    extern int x70_dialog_active(void) __attribute__((weak));
    return (x70_canvas_active && x70_canvas_active()) ||
        (FM_TextEntry_active && FM_TextEntry_active()) ||
        (x70_dialog_active && x70_dialog_active());
}

/* Keep raw row identities stable. The setting availability gate supplies
 * stock's hidden flags; only stock rebuilds/recoveries move its cursor.
 * The rows are the ones make_item built, in key order, in the page's
 * declared row storage. No row array lives on the caller's stack: this runs
 * on the stock UI task (task 1) around row visibility callbacks that are
 * themselves deep (RECIPES UPDATE/REVERT capture the current settings), and
 * a MAX_ROWS-sized local overflowed that task's stack guard (NOTES.md). */
static int refresh_page_rows(const struct x70_menu_item *page)
{
    int index = x70_menu_internal_item_index(page);
    unsigned int count, used = 0, visible = 0, i;
    unsigned int mask[MASK_WORDS] = {0};
    struct x70_menu_node *node = &x70_menu_nodes[index];
    int active = READ(menu_cursor.node_0) == node;
    count = x70_menu_page_count[index];
    if (count > MAX_ROWS) { x70_menu_status |= 2; FM_LOG(Framework_Error, page, 2, 0); count = MAX_ROWS; }
    for (i = 0; i < count; ++i) {
        const struct x70_menu_item *row = x70_menu_page_rows[index][i];
        int row_index = x70_menu_internal_item_index(row);
        if (row_index < 0) { x70_menu_status |= 16; FM_LOG(Framework_Error, row, 16, 0); continue; }
        x70_menu_page_rows[index][used] = row;
        node->children_18[used].key = row->key;
        /* Even read-only/action rows need their setting ID in the native
         * description. Their allocated nodes have no selectable children. */
        node->children_18[used].node = &x70_menu_nodes[row_index];
        node->records_1c[used].word[0] = node->records_1c[used].word[1] = (int)x70_menu_item_label_resource(row);
        if (x70_menu_item_shown(row)) { ++visible; mask[used / 32] |= 1u << (used % 32); }
        ++used;
    }
    x70_menu_page_count[index] = used;
    node->children_18[used].key = X70_MENU_CHILD_END_KEY;
    node->children_18[used].node = 0;
    if (active && memcmp(mask, visible_masks[index], sizeof mask)) {
        /* A value-only refresh leaves the native row report in place. */
        /* The native routine keeps a valid current row. If it became hidden,
         * recover toward the preceding available row using stock UP (0x18). */
        ui_menu_rebuild_visible_rows(0, node->index_0, X70_MENU_CODE(0x18));
        if (READ(menu_cursor.node_0) == node) ui_menu_snapshot_current_report(node->index_0);
    }
    memcpy(visible_masks[index], mask, sizeof mask);
    return visible != 0;
}

int x70_menu_page_presentable(const struct x70_menu_item *opener)
{
    if (!opener) return 0;
    const struct x70_menu_item *page = opener->open_page ? opener->open_page : opener;
    int index = x70_menu_internal_item_index(page);
    if (index < 0 || !page->page || page->draw) return 0;
    unsigned int count = x70_menu_page_count[index];
    if ((!count && !page->page->body) || count > MAX_ROWS) return 0;
    unsigned int row;
    for (row = 0; row < count; ++row) {
        const struct x70_menu_item *child = x70_menu_page_rows[index][row];
        if (!child || child->draw) return 0;
    }
    return 1;
}

int x70_menu_page_present(const struct x70_menu_item *opener)
{
    if (!x70_menu_page_presentable(opener) || presented_count >= PRESENTATION_DEPTH) return -22;
    const struct x70_menu_item *page = opener->open_page ? opener->open_page : opener;
    int index = x70_menu_internal_item_index(page);
    unsigned int i;
    for (i = 0; i < presented_count; ++i) {
        const struct x70_menu_item *active = presented_openers[i];
        if ((active->open_page ? active->open_page : active) == page) return -16;
    }
    presented_focus[presented_count] = 0;
    presented_openers[presented_count] = opener;
    presented_previous[presented_count++] = x70_menu_page_openers[index];
    x70_menu_page_openers[index] = opener;
    /* A page with no visible row opens empty. */
    (void)refresh_page_rows(page);
    ++presentation_generation;
    return 0;
}

int x70_menu_page_present_end(const struct x70_menu_item *opener)
{
    if (!presented_count || presented_openers[presented_count - 1] != opener) return -22;
    const struct x70_menu_item *page = opener->open_page ? opener->open_page : opener;
    int index = x70_menu_internal_item_index(page);
    x70_menu_page_openers[index] = presented_previous[--presented_count];
    ++presentation_generation;
    if (page->event)
        FM_LOG_VOID(page, page->event, Callback_Event, X70_MENU_INACTIVE, 0,
                     page->event(page, X70_MENU_INACTIVE));
    return 0;
}

void x70_menu_page_present_focus(const struct x70_menu_item *row)
{
    if (presented_count) presented_focus[presented_count - 1] = row;
}

const struct x70_menu_item *x70_menu_page_focus(void)
{
    if (presented_count) return presented_focus[presented_count - 1];
    if (!READ(menu_cursor.active_1368) || !READ(menu_cursor.node_0)) return 0;
    return x70_menu_row_item(READ(menu_cursor.node_0), READ(menu_cursor.start_8));
}

int x70_menu_closing(void) { return READ(x70_menu_close_pending) != 0; }

enum x70_menu_activation x70_menu_activate(const struct x70_menu_item *row, unsigned int *key)
{
    int result;
    if (!row || !row->activate) return X70_MENU_ACTIVATION_OPEN;
    result = FM_LOG_INT(row, row->activate, Callback_Activate, 0x10, 1, row->activate(row, 0x10));
    if (x70_menu_closing()) return X70_MENU_ACTIVATION_CLOSE;
    if (result == -1) return X70_MENU_ACTIVATION_OPEN;
    if (result <= X70_MENU_KEY_TO_STOCK(0) && result >= X70_MENU_KEY_TO_STOCK(63)) {
        if (key) *key = (unsigned int)(X70_MENU_KEY_TO_STOCK(0) - result);
        return X70_MENU_ACTIVATION_KEY;
    }
    return X70_MENU_ACTIVATION_DONE;
}

unsigned int x70_menu_page_presentation_generation(void) { return presentation_generation; }
int x70_menu_page_presenting(void) { return presented_count != 0; }

int x70_menu_internal_prepare_open(const struct x70_menu_item *opener)
{
    const struct x70_menu_item *page = opener->open_page ? opener->open_page : opener;
    struct x70_menu_node *node = x70_menu_item_node(page), *ancestor;
    unsigned int depth = 0, b;
    int index = x70_menu_internal_item_index(page), ready;
    if (!page->page) return !x70_menu_internal_has_choices(page) || x70_menu_internal_refresh_choices(page);
    parent_screens[index] = overlay_current_event_id();
    if (parent_screens[index] != X70_MENU_CARD_SCREEN) card_origin_screen = parent_screens[index];
    for (ancestor = READ(menu_cursor.node_0); ancestor && depth < 9; ancestor = ancestor->parent_14) {
        if (ancestor == node) { x70_menu_status |= 16; return 0; }
        ++depth;
    }
    if (depth == 9) { x70_menu_status |= 16; return 0; }
    /* Retain ancestor leases; only an approved, inactive root can be leased
     * to this logical page before native descent or any indexed access. */
    if (x70_menu_page_root_acquire((unsigned int)index) < 0) {
        x70_menu_status |= 16;
        return 0;
    }
    node->parent_14 = READ(menu_cursor.node_0);
    for (b = 0; b < x70_menu_binding_count; ++b)
        if (x70_menu_bindings[b]->node == node->parent_14) x70_menu_item_binding[index] = x70_menu_bindings[b];
    x70_menu_page_openers[index] = opener;
    opening_page = page;
    ready = refresh_page_rows(page);
    opening_page = 0;
    return ready;
}

int x70_menu_internal_descend(const struct x70_menu_item *opener,
    int (*dispatch)(int,int,int,int),int event,int menu,int count,int extra)
{
    struct x70_menu_node *parent=READ(menu_cursor.node_0);
    struct x70_menu_child *child=&parent->children_18[READ(menu_cursor.start_8)];
    struct x70_menu_node *saved=child->node;
    const struct x70_menu_item *previous=opening_page;
    int result;
    /* A choice still belongs to its current card. Only a new card replaces
     * the opening scope while stock queries its context-dependent values. */
    if (opener->open_page || opener->page)
        opening_page=opener->open_page?opener->open_page:opener;
    if(opener->open_page)child->node=x70_menu_item_node(opener->open_page);
    result=dispatch(event,menu,count,extra);
    opening_page=previous;
    child->node=saved;
    return result;
}

int x70_menu_cards_initial_value(int phase,unsigned int menu_key,int setting,unsigned int *value)
{
    const struct x70_menu_item *page=opening_page;
    struct x70_menu_node *node;
    int key;
    if(phase==0x11){
        /* BACK from a card's popup: stock re-reads the card's row from the
         * setting, not from the row it saved on descent. Return to that row. */
        node=READ(menu_cursor.node_0);
        if(!node||node->index_0!=(int)menu_key||node->id_8!=setting||
           !x70_menu_page_slot_root(menu_key))return 0;
        *value=READ(menu_cursor.saved_fd0[menu_key]);return 1;
    }
    if(phase!=0x10||!page||!page->page)return 0;
    node=x70_menu_item_node(page);
    if(!node||node->index_0!=(int)menu_key||node->id_8!=setting)return 0;
    key=page->page->initial_key ?
        FM_LOG_CALL(page,page->page->initial_key,Callback_Query,0,0,page->page->initial_key(page)) :
        (int)READ(menu_cursor.saved_fd0[node->index_0]);
    if(key<0)return 0;
    *value=(unsigned int)key;return 1;
}

/* Cards use stock white for enabled list text; the template's default
 * foreground is gray. Keep stock's selected band and disabled-row style. */
void (*x70_menu_row_status_observer)(int status);
void x70_menu_cards_row_palette(int selected,int status,struct item_019c *item)
{
    if(x70_menu_row_status_observer)x70_menu_row_status_observer(status);
    overlay_set_selection_value_palette(selected,status,item);
    if(item&&x70_menu_internal_current_page()&&!selected&&status<2){
        /* Target record: X30 1.03 keeps fg/fg_alpha 4 bytes below the X70 names. */
        struct x70_item_record *record=(struct x70_item_record *)item;
        record->fg=TEXT_WHITE;record->fg_alpha=255;
    }
}
FM_HOOK_CALL(overlay_draw_menu_tree, overlay_set_selection_value_palette, 1, x70_menu_cards_row_palette);

static void refresh_current(void)
{
    const struct x70_menu_item *page = x70_menu_internal_current_page();
    /* While a choice is open its saved parent positions stay immutable.
     * Refresh the card on return; dynamic labels still draw each pass. */
    if (page && x70_menu_internal_active_item() == page) refresh_page_rows(page);
}

int x70_menu_report_destination(void)
{
    const struct x70_menu_item *item = x70_menu_internal_active_item();
    if (item && item->page) return 1;
    return ui_menu_classify_report_destination();
}

/* ui_menu_snapshot_current_report runs after stock updates the cursor node
 * and selected row. Drain here so choice callbacks never redraw the popup. */
int x70_menu_snapshot_report_destination(void)
{
    int result = x70_menu_report_destination();
    drain_choice_redraw();
    return result;
}

/* A row of a plain-row binding (BUTTON/DIAL SETTING) shown in the native
 * tree: its value takes the card value column too. */
static const struct x70_menu_item *plain_value_row(int index, int setting)
{
    unsigned int b, row;
    for (b = 0; b < READ(x70_menu_binding_count); ++b) {
        const struct x70_menu_binding *binding = x70_menu_bindings[b];
        if (!binding->plain_rows || binding->node->index_0 != index) continue;
        for (row = 0; row < binding->added; ++row)
            if (x70_menu_item_setting(binding->items[row]) == (unsigned int)setting)
                return binding->items[row];
    }
    return 0;
}

static const struct x70_menu_item *card_value_row(int index, int setting,
                                                const struct x70_menu_item **owner)
{
    const struct x70_menu_item *page = x70_menu_internal_current_page();
    unsigned int row;
    int item_index;
    if (!page || x70_menu_internal_active_item() != page ||
        x70_menu_item_node(page)->index_0 != index) {
        *owner = 0;
        return plain_value_row(index, setting);
    }
    item_index = x70_menu_internal_item_index(page);
    for (row = 0; row < x70_menu_page_count[item_index]; ++row) {
        const struct x70_menu_item *item = x70_menu_page_rows[item_index][row];
        if (x70_menu_item_setting(item) != (unsigned int)setting) continue;
        *owner = page;
        return item;
    }
    return 0;
}

/* A list row that opens a page and declares its own value. Stock would show
 * the record of the page's row whose key equals the current value: a row
 * label, such as the first row's. */
static const struct x70_menu_item *page_opener_value_row(int setting)
{
    unsigned int i;
    for (i = 0; i < READ(x70_menu_item_count); ++i) {
        const struct x70_menu_item *item = x70_menu_items[i];
        if (item->page && (item->value_text || item->value_label) &&
            x70_menu_item_setting(item) == (unsigned int)setting)
            return item;
    }
    return 0;
}

/* A row of a no_row_values binding: its list shows no value beside it. */
static int valueless_row(int index, int setting)
{
    unsigned int b, row;
    for (b = 0; b < READ(x70_menu_binding_count); ++b) {
        const struct x70_menu_binding *binding = x70_menu_bindings[b];
        if (!binding->no_row_values || binding->node->index_0 != index) continue;
        for (row = 0; row < binding->stock_rows + READ(binding->added); ++row)
            if (binding->children[row].node && binding->children[row].node->id_8 == setting)
                return 1;
    }
    return 0;
}

/* The shooting list's value and selected-row lookups (selection tree). */
int x70_menu_list_value_resource(int index, int setting, int key, int word)
{
    const struct x70_menu_item *item, *current = x70_menu_internal_current_page();
    if (word == 0 && valueless_row(index, setting)) return 0;
    /* A popup opened from a card page: stock redraws the page behind it in
     * the selection tree, whose popup-background value column falls left of
     * the card's labels (a page opener's value, or its first row's label).
     * The card shows no values behind a popup, as its other rows show none. */
    if (current && x70_menu_internal_active_item() != current &&
        x70_menu_item_node(current)->index_0 == index)
        return 0;
    item = page_opener_value_row(setting);
    if (item) return (int)x70_menu_item_value_resource(item);
    return ui_menu_read_child_record_word(index, setting, key, word);
}

/* The native tree's word-0 value lookup. Popup names use a separate
 * word-1 call; card value records stay zero even for custom formatters. */
int x70_menu_cards_value_resource(int index, int setting, int key, int word)
{
    const struct x70_menu_item *page, *item, *previous;
    unsigned int resource;
    item = word == 0 ? card_value_row(index, setting, &page) : 0;
    if (!item) return x70_menu_list_value_resource(index, setting, key, word);
    /* Install the opener before querying a context-dependent formatter. */
    previous = opening_page; opening_page = page;
    resource = x70_menu_item_value_resource(item);
    opening_page = previous;
    return (int)resource;
}

#define VALUE_END 580
#define VALUE_COLUMN 120u
unsigned int x70_menu_cards_value_caption(struct ov48u_selection_value_request *request)
{
    const struct x70_menu_item *page, *previous;
    struct x70_text_view view;
    const struct x70_text_resource *resource;
    const struct x70_bitmap_resource *bitmap;
    struct state_019c saved;
    const char *text;
    int stock_bitmap;
    unsigned int artwork;
    int font = ov48u_panel_font;
    if (!request || !card_value_row(request->event, request->setting, &page))
        return overlay_draw_selection_caption(request);
    resource = x70_text_view(request->resource, &view);
    /* A mod bitmap value (a pictogram in the icon-glyph cell) takes the
     * value column; stock would place a caption bitmap at the label icon. */
    bitmap = resource ? 0 : x70_bitmap_resource(request->resource);
    /* Stock places an alignment-4 pictogram caption (a film badge) at the
     * label icon; other stock values already land in the value column. */
    stock_bitmap = !resource && !bitmap && request->alignment == 4 &&
        (request->resource >> 24) == 0xffu;
    /* A choice that names artwork (its caption and pictogram, the resource
     * popups list) shows the pictogram, as Focalized UI's value column does.
     * Stock would place the whole resource at the label icon. */
    artwork = resource && !resource->row_label ? resource->icon : 0;
    if (request->resource && !bitmap && !stock_bitmap && !artwork &&
        (!resource || resource->row_label))
        return overlay_draw_selection_caption(request);
    previous = opening_page; opening_page = page;
    text = resource ? resource->text ? resource->text : resource->text_fn ? resource->text_fn(resource) : 0 : 0;
    app_copy_bytes(&saved, ov48b_palette, sizeof saved);
    if (resource && resource->dimmed && resource->dimmed(resource))
        overlay_set_selection_value_palette(0, 2, 0);
    /* Stock C1 AUTO3 (resource 0x53f) uses x=460, extent=120 and native
     * alignment 2. Its anchor is OSD 580, before the pane/LCD transform.
     * A text value wider than its column (or its own fit_width) shrinks into
     * it, so it never runs left into the row's label. */
    if (bitmap)
        /* Drawn like the label icon: its declared size centered in the
         * 48x48 row frame. End its ink where text values end (measured LCD
         * x 647), clear of the submenu arrow. */
        x70_resource_row_icon(resource ? resource->icon : request->resource, 574 - bitmap->width,
                              (request->row - 1) * 24);
    else if (stock_bitmap)
        /* A stock pictogram value, such as a film badge: stock would place
         * it at the label icon. It takes the value column, as on the stock
         * FILM SIMULATION BKT page. */
        x70_resource_row_icon(request->resource, 574 - 48, (request->row - 1) * 24);
    else if (artwork) {
        const struct x70_bitmap_resource *pictogram = x70_bitmap_resource(artwork);
        x70_resource_row_icon(artwork, 574 - (pictogram ? pictogram->width : 48), (request->row - 1) * 24);
    } else if (text && *text) {
        unsigned int column = resource && resource->fit_width ? resource->fit_width : VALUE_COLUMN;
        if (x70_text_native_width(text) > (int)column)
            x70_text_native_fit_current(VALUE_END - (int)column, (request->row - 1) * 24, text, column);
        else
            x70_text_native_box_current(VALUE_END - VALUE_COLUMN, (request->row - 1) * 24, VALUE_COLUMN, text,
                                        X70_TEXT_RIGHT);
    }
    /* Claiming the caption skips 019FC324..019FC364 in the native tree.
     * Preserve that branch's value backing in its original bank/palette. */
    /* Keep the C1 column's backing on blank cells below the first row too.
     * It is card chrome; an absent value contributes no text object. */
    if (request->phase == 1 && (request->resource || request->row > 5) &&
        request->mode != 5 && request->mode != 3 && request->mode != 6) {
        overlay_select_panel_font(0x10);
        overlay_set_palette_components(0x1c, 0xcc, 0x6d, 0xcc);
        ++x70_menu_value_backing;
        overlay_fill_grid_rectangle(0x18, 0x1e, (signed char)request->row, 1, 2,
                                   X70MOD_MENU_RESOURCE_0002F0_ID);
        --x70_menu_value_backing;
        overlay_select_panel_font(font);
    }
    app_copy_bytes(ov48b_palette, &saved, sizeof saved);
    opening_page = previous;
    /* Claim the caption in the native pass, before the generic item draw
     * would interpret x=-20 as a continuing pen position for mod text. */
    return 1;
}

/* The native selector also offers a stock title for the borrowed menu slot.
 * Keep its plate; the card owns the caption in this synchronous draw scope. */
static int rendering_card_title;
void x70_menu_cards_stock_title(int column, int row, int resource)
{
    if (!rendering_card_title) overlay_draw_grid_resource(column,row,resource);
}

void x70_menu_card_render(int index, int variant)
{
    const struct x70_menu_item *page = x70_menu_internal_current_page();
    void (*style)(int) = x70_menu_style_scope;
    int previous_title_scope=rendering_card_title;
    if (page) index = x70_menu_item_node(page)->index_0;
    rendering_card_title=page!=0;
    overlay_render_menu_item_variant_with_primary_state(index, variant);
    rendering_card_title=previous_title_scope;
    if (page) {
        WRITE(x70_menu_card_draws, READ(x70_menu_card_draws) + 1);
        const struct x70_menu_item *previous = opening_page;
        /* Stock drawing can yield while BACK advances the live cursor.
         * Query this in-flight card's title with its captured page context. */
        opening_page = page;
        const char *title = page->page->title_text ? FM_LOG_CALL(page,page->page->title_text,Callback_Query,0,0,page->page->title_text(page)) :
            page->page->title ? page->page->title : page->label;
        opening_page = previous;
        unsigned short *origin = (unsigned short *)(ov48b_halfwords + 12);
        unsigned short pane_x = origin[0], pane_y = origin[1];
        int saved = ov48u_panel_font;
        int x = page->icon_resource ? 128 : 80;
        if (style) style(1);
        /* The whole header is absolute, including its plate and icon. The
         * native row renderer can leave the sliding body pane selected. */
        origin[0] = origin[1] = 0;
        overlay_fill_grid_palette_box(4, 2, 0x20, 3, 0x10, 0x7d);
        overlay_select_panel_font(X70_MENU_BANK);
        overlay_apply_grid_palette(0x7d);
        if (page->icon_resource) x70_resource_row_icon(page->icon_resource, 80, 24);
        if (title && *title) {
            struct menu_text_object *previous = ov48b_object_lists[X70_MENU_BANK].tail;
            struct menu_text_object *created;
            /* Card titles use absolute coordinates, as the previous template
             * adapter did; row resources retain the stock sliding pane. */
            x70_text_native_current(x, 24, title, X70_TEXT_LEFT);
            created = ov48b_object_lists[X70_MENU_BANK].tail;
            if (created && created != previous)
                created->animated = x70_menu_internal_active_item() == page;
        }
        origin[0] = pane_x; origin[1] = pane_y;
        overlay_draw_resource_border(MENU_TEXT_STOCK_HELP_FOOTER);
        overlay_select_panel_font(saved);
        if (style) style(0);
    }
}

/* The generic card draws a RIGHT marker unless this predicate suppresses
 * it. An immediate action has no child screen; page/choice rows do. */
unsigned int x70_menu_card_arrow(const void *request)
{
    const struct x70_menu_item *item = x70_menu_internal_active_item(), *row;
    if (item && item->page) {
        row = x70_menu_row_item(READ(menu_cursor.node_0), READ(menu_cursor.start_8));
        if (row && !row->page && !row->open_page && !x70_menu_internal_has_choices(row) && !row->event) return 1;
    }
    return overlay_alternate_choice_is_enabled(request);
}

/* The generic card centers a short list against value_c. For mod cards
 * its render summary uses the actual row count up to six, keeping row 0
 * at y=96. The UI node still has six slots for stock paging/navigation. */
int x70_menu_card_summary(int index, void *summary)
{
    unsigned int i, *words = summary;
    int result = menu_tree_summarize_node(index, summary);
    if (!summary) return result;
    for (i = 0; i < READ(x70_menu_item_count); ++i) {
        if (x70_menu_items[i]->page && x70_menu_nodes[i].index_0 == index &&
            READ(menu_tree_roots[index]) == &x70_menu_nodes[i]) {
            unsigned int row, rows = 0;
            for (row = 0; row < READ(x70_menu_page_count[i]); ++row) {
                const struct x70_menu_item *item = x70_menu_page_rows[i][row];
                if (x70_menu_item_shown(item)) ++rows;
            }
            if (rows && rows < 6) words[2] = rows;
            break;
        }
    }
    return result;
}

extern int x70_dialog_request_redraw(void) __attribute__((weak));
extern int FM_TextEntry_nativeRedraw(void) __attribute__((weak));

extern unsigned short overlay_current_event_reset_alias(void);
enum { NO_SCENE = 0xfff };

void x70_menu_redraw(void)
{
    const struct x70_menu_item *page;
    if (presented_count) {
        const struct x70_menu_item *opener = presented_openers[presented_count - 1];
        void (*observer)(void) = READ(x70_menu_page_presentation_observer);
        refresh_page_rows(opener->open_page ? opener->open_page : opener);
        ++presentation_generation;
        if (observer) observer();
        /* Stock redraws only a card it shows itself (a stock screen opened
         * from a presented page). */
        if (!x70_menu_internal_current_page()) return;
    }
    if (READ(x70_menu_close_pending)) return;
    if (FM_TextEntry_nativeRedraw && FM_TextEntry_nativeRedraw()) return;
    if (x70_dialog_request_redraw && x70_dialog_request_redraw()) return;
    refresh_current();
    page = x70_menu_internal_current_page();
    if (page && x70_menu_internal_active_item() == page &&
        overlay_current_event_id() == X70_MENU_CARD_SCREEN)
        /* Keep the full selected-card render. The generic 41e9 replay can
         * reuse an old pass; deferred selection waits for a main-UI event.
         * Stock's notifier posts the selected command to its own queue. */
        ui_notify_record_event(X70_MENU_CARD_COMMAND, 0);
    else if (page) x70_menu_cards_request();
    /* At start-up a change can ask before stock drew its first scene. Its redraw would then draw scene 0xfff, past
     * the end of its scene table. The first scene reads the change anyway. */
    else if (overlay_current_event_reset_alias() != NO_SCENE) playback_post_event_41e9(REDRAW);
}

void x70_menu_refresh(void) { x70_menu_redraw(); }

void x70_menu_update_availability(void)
{
    const struct x70_menu_node *node = READ(menu_cursor.node_0);
    if (!READ(menu_cursor.active_1368) || !node || READ(x70_menu_close_pending)) return;
    /* Event 0x15 only rebuilds the row states (ui_menu_rebuild_visible_rows). */
    menu_cursor_dispatch_and_refresh(X70_MENU_CODE(0x15), node->index_0, X70_MENU_CODE(0x17), 0);
    x70_menu_redraw();
}

int x70_menu_internal_page_event(const struct x70_menu_item *item, int event)
{
    const struct x70_menu_item *row;
    int result;
    if (event == X70_MENU_CODE(0x11)) {
        struct x70_menu_node *before = READ(menu_cursor.node_0);
        unsigned int screen = parent_screens[x70_menu_internal_item_index(item)];
        x70_menu_internal_dispatch_nested = 1;
        result = menu_cursor_dispatch_and_refresh(event, before->index_0, X70_MENU_CODE(0x17), 0);
        x70_menu_internal_dispatch_nested = 0;
        if (READ(menu_cursor.node_0) != before) {
            if (x70_menu_internal_current_page() || !screen) x70_menu_cards_request();
            else ui_submit_record_event(FM_sceneCommand(screen));
        }
        return result;
    }
    if (event != X70_MENU_CODE(0x10) && event != 10 && event != 11) return -1;
    row = x70_menu_row_item(READ(menu_cursor.node_0), READ(menu_cursor.start_8));
    if (!row) return 1;
    if (row->activate) {
        result = FM_LOG_INT(row, row->activate, Callback_Activate, event, 1, row->activate(row, x70_menu_internal_api_event(event)));
        if (result != -1) return result;
    }
    if (!row->page && !row->open_page && !x70_menu_internal_has_choices(row) && !row->event) return 1;
    if (!x70_menu_internal_prepare_open(row)) return 1;
    x70_menu_internal_dispatch_nested = 1;
    result = x70_menu_internal_descend(row,menu_cursor_dispatch_and_refresh,
        0x10,x70_menu_item_node(item)->index_0,0x17,0);
    x70_menu_internal_dispatch_nested = 0;
    if (x70_menu_internal_active_item() == (row->open_page ? row->open_page : row)) {
        x70_menu_cards_request();
    }
    return result;
}

/* A shutter half-press closes the SHOOTING MENU (scene 0xe3). Over a stock
 * page, stock then posts the shooting scene 1. Over a card, the report names
 * the mod page's own root, which stock's page switch does not know, so it
 * replays the current scene: the card screen borrowed from SOUND SET-UP, which
 * with no card active draws SOUND SET-UP over live view. When the card screen
 * reaches overlay_prepare_event_view with the menu closed (that replay or a
 * later redraw), substitute the shooting scene stock would have posted, before

 * its alias resolution selects the drive-mode page. x70_menu_dispatch now
 * also completes that close as the stock list's (README.md, "Half-press over
 * a card, then MENU"); this stays for a card screen replayed after a close. */
#define SHOOTING_MENU_SCENE FUJIMOD_SCENE_RECMENU
#define SHOOTING_SCENE FUJIMOD_SCENE_RECSTART
unsigned int x70_menu_cards_closed_scene(unsigned int scene)
{
    if (scene != X70_MENU_CARD_SCREEN || READ(menu_cursor.active_1368) ||
        card_origin_screen != SHOOTING_MENU_SCENE)
        return scene;
    return SHOOTING_SCENE;
}

#endif

int x70_menu_cards_index(void)
{
    const struct x70_menu_item *opener = x70_menu_page_opener();
    const struct x70_menu_item *page;
    struct x70_menu_node *node, *current = READ(menu_cursor.node_0);
    if (!opener || !current) return -1;
    page = opener->open_page ? opener->open_page : opener;
    if (!page->page) return -1;
    node = x70_menu_item_node(page);
    /* A popup shares its card's index. Do not redirect a different active
     * page merely because an opener/context remains cached by the library. */
    if (!node || current->index_0 != node->index_0) return -1;
    return node->index_0;
}

int x70_menu_cards_select_index(void)
{
    int index = ui_menu_get_report_field_04();
    extern int x70_qfn_fn_frontend_index(int index) __attribute__((weak));
    if (x70_menu_cards_index() >= 0) return X70_MENU_CARD_SELECTION_INDEX;
    return x70_qfn_fn_frontend_index ? x70_qfn_fn_frontend_index(index) : index;
}

void x70_menu_cards_draw(void)
{
    extern int FM_TextEntry_nativeDraw(void) __attribute__((weak));
    if (FM_TextEntry_nativeDraw && FM_TextEntry_nativeDraw()) return;
    extern int x70_dialog_menu_scene(void) __attribute__((weak));
    /* Dialogs replace the card or its choice popup in this native pass.
     * The unchanged cursor/opener rebuilds the same screen on dismissal. */
    if (x70_dialog_menu_scene && x70_dialog_menu_scene()) return;
    int index = x70_menu_cards_index();
    if (index >= 0) x70_menu_card_render(index, 0);
    else overlay_dispatch_category_2e();
}

void x70_menu_cards_request(void)
{
    /* Stock selects and defers the command. Its notification/replay path
     * owns preparation; no overlay packet or sender identifier edit. */
    ui_handle_menu_execution_event(X70_MENU_CARD_SELECT_EVENT);
}
