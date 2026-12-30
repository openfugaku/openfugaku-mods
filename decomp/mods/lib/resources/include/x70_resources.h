/* lib/resources: mod text that stock draws through its own resource path
 * (README.md). A row record, or any stock drawing call, names a resource
 * by id; for a mod text resource the id is the declaration's address in the
 * mod region (stock ids are below 0xde7 or carry the 0xfc..0xff prefixes). */
#ifndef X70_RESOURCES_H
#define X70_RESOURCES_H

/* A resource id: a stock id, or a mod declaration's address (pointer-wide). */
typedef __UINTPTR_TYPE__ x70_resource_id;

#define X70_TEXT_ROW_LIST 1
#define X70_TEXT_ROW_CARD 2
#define X70_TEXT_ROW_PLAIN 3  /* a list without an icon column: no icon advance */
#define X70_TEXT_ROW_CARD_PLAIN 4 /* a card page without an icon column */

#define X70_TEXT_RESOURCE_MAGIC 0x58545852u  /* "RXTX" */
struct x70_text_resource {
    unsigned int magic;               /* X70_TEXT_RESOURCE_MAGIC */
    const char *text;                 /* UTF-8/BMP; null uses text_fn */
    const char *(*text_fn)(const struct x70_text_resource *resource);
    unsigned int icon;                /* optional stock icon-only resource, e.g. 0x895 */
    short indent;                     /* overlay pixels before the text (room for a mod icon) */
    /* Nonzero: a row label in stock's row-string form (an icon slot, then
     * the name), so items positioned at the icon column put the text one
     * icon advance right. LIST/CARD choose the stock fit budget consistently
     * in both normal and behind-popup draws. Zero: plain values/popup names. */
    short row_label;
    /* Optional: nonzero draws popup and plain card values in stock's disabled palette
     * (e.g. a distance outside the lens's focus range); the owner decides
     * whether the selected row stays undimmed. */
    int (*dimmed)(const struct x70_text_resource *resource);
    /* Optional plain tree-item text width in native OSD units. Shrink the
     * Latin cells to fit without truncating; zero retains normal text. */
    unsigned int fit_width;
    /* Optional stock label whose width a row label fits, for a list narrower
     * than the menu lists; zero keeps theirs. */
    unsigned int fit_label;
};

#define X70_TEXT_RESOURCE(name) \
    const struct x70_text_resource name __attribute__((used, aligned(4)))

/* Preserve the first native glyph of a catalogue label (for example its
 * L/M/S badge), followed by a new UTF-8 suffix. The buffer is permanent and
 * filled on demand after stock's language catalogue is initialized. */
struct x70_stock_prefix_resource {
    struct x70_text_resource resource;
    unsigned int source;
    const char *suffix;
    char *buffer;
    unsigned int capacity;
};
const char *x70_text_stock_prefix(const struct x70_text_resource *resource);
#define X70_STOCK_PREFIX_TEXT(name, source_id, suffix_text) \
    static char name##_buffer[sizeof(suffix_text) + 3]; \
    const struct x70_stock_prefix_resource name __attribute__((used, aligned(4))) = { \
        .resource = { .magic = X70_TEXT_RESOURCE_MAGIC, .text_fn = x70_text_stock_prefix }, \
        .source = source_id, .suffix = suffix_text, \
        .buffer = name##_buffer, .capacity = sizeof(name##_buffer) \
    }

/* The id stock drawing calls take for a resource. */
#define X70_RESOURCE_ID(resource) ((x70_resource_id)&(resource))

/* Caller-owned storage for reading a mod text resource. A pooled id's
 * resource is built into it (x70_resource_pool.h); owner and index are
 * its pool entry's. */
struct x70_text_view {
    struct x70_text_resource resource;
    const void *owner;
    int index;
};
/* The resource an id names, or null for stock ids: a declaration, or
 * &view->resource for a pooled id. Valid while *view is. */
const struct x70_text_resource *x70_text_view(x70_resource_id id, struct x70_text_view *view);
/* Nonzero when an id names a mod text resource. */
int x70_text_id(x70_resource_id id);
/* Borrowed UTF-8 rendering of a stock or mod text resource. */
const char *x70_resource_caption(unsigned int resource, int omit_icon);
/* Resolve a text or value resource to its leading font glyph or vector id. */
unsigned int x70_resource_artwork(unsigned int resource);
/* Stock font glyph or bitmap in the shared menu icon column, fitted and
 * centered using native metrics. Current UILIB palette, pane and clip apply. */
void x70_resource_row_icon(unsigned int icon, int x, int y);
/* Nonzero while a mod row's bitmap icon (its own or a bound stock one, e.g.
 * a recipe's film badge) is being queued: a menu theme tints it like the
 * row label, as stock does for its own row icons. */
extern volatile unsigned int x70_resources_row_icon_depth;
/* Scoped native catalog offer. The owner installs/restores it around a
 * synchronous canvas call; NULL delegates to the existing catalog adapters. */
extern unsigned short *(*x70_resources_catalog_offer)(unsigned int resource, int variant);
/* Raw tree resource requests before translation. Aligned requests use stock
 * value/bracket alignment; other requests are grid-positioned row labels. */
extern void (*x70_resources_tree_resource_observer)(
    int column, int row, unsigned int resource, int aligned);
/* Optional observer of each value-popup row overlay_draw_selection_tree
 * draws (its first overlay_draw_selection_value site: event, setting, text
 * column, grid row, brackets on the cursor row), before the row is drawn. */
struct ov48u_selection_value_request;
extern void (*x70_resources_popup_row_observer)(const struct ov48u_selection_value_request *request);
/* A setting's option-list footer: called after the highlighted row (stock
 * brackets) is drawn, where stock draws its own per-option notes (WIDE
 * CONVERSION LENS, SHUTTER TYPE). Returns 0, or -1 when the table is full
 * or the arguments are invalid. Supply draw, describe, or both. */
typedef void (*x70_popup_footer_fn)(const struct ov48u_selection_value_request *request);
/* Other renderers can read the same option's text without drawing a stock
 * footer. The returned text is valid until the next description read. */
typedef const char *(*x70_option_description_fn)(unsigned int key);
int x70_resources_popup_footer_add(unsigned int setting, x70_popup_footer_fn draw,
                                  x70_option_description_fn describe);
const char *x70_resources_option_description(unsigned int setting, unsigned int key);
/* Optional observer of each row overlay_draw_choice_list draws (Fn's list,
 * HIGH PERFORMANCE and the like: event, setting, column, grid row, brackets),
 * before the row is drawn. */
extern void (*x70_resources_choice_row_observer)(const struct ov48u_selection_value_request *request);

#endif
