/* lib/menu: mod rows in stock menus (README.md).
 *
 * A mod declares rows with X70_MENU_ITEM and lists the binding library of
 * the menu it extends (lib/menu-shooting, lib/menu-setup) in mod.json. The
 * binding owns that node's child/record table words; this library owns the
 * shared live-overlay, input and cursor-dispatch hooks and routes them to the active
 * row. Items are collected from section .x70mod.menu_items, ordered by key. */
#ifndef X70_MENU_H
#define X70_MENU_H

#include "fm_menu_kind.h"
#include "../../../include/fm_mod_declarations.h"

#include "x70_menu_page_body.h"
#include <limits.h>
#include "x70_settings.h"
#include "x70_mod_settings.h"
#include "x70_bitmaps.h"
#include "x70_trigger.h"
#include "x70_menu_types.h"

/* Maximum total rows in a binding that uses the optional display order. */
#define X70_MENU_ORDER_ROWS 64

#ifndef READ
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define WRITE(lvalue, value) (*(volatile __typeof__(lvalue) *)&(lvalue) = (value))
#endif

/* Stock tree layouts are shared with stock-backed readers in x70_menu_types.h. */
/* Optional presentation transform for a stock footer hint resource's LCD
 * rectangle; a theme leaves the hints it does not move unchanged. The
 * renderer and input consumers use the same theme placement. */
extern void (*x70_menu_footer_layout)(unsigned int resource, int *left, int *right, int *top);
/* For screen overlays: the LCD columns [left, right) of the footer hints
 * (text grid resources reaching into the help bar: BACK EXIT, OK SET and
 * the like) on screen, as placed by x70_menu_footer_layout: those of the
 * render being drawn, else of the latest render that drew any, which stock
 * keeps showing. Returns 0 before any render drew one. */
int x70_menu_footer_hints(int *left, int *right);
/* For text a mod draws in the help bar itself (a popup's note strip): the
 * LCD columns [left, right) it covers count as footer hints of the render
 * being drawn, so screen overlays (the FujiMod footer) keep clear of it. */
void x70_menu_footer_cover(int left, int right);

/* Monotonic count of stock ui_apply_setting notifications. This is shared
 * by every mod using lib/menu and advances at its snapshot update boundary. */
unsigned int x70_settings_generation(void);
/* Register a boot-time observer after the setting snapshot updates. Callbacks
 * run on the UI task; registration is idempotent for each function pointer. */
int x70_settings_generation_observe(void (*observer)(unsigned int generation));

/* Custom item callback events, X70 values on every body: 4/5 up/down, 0x10 enter or
 * confirm (also 10/11), 0x11 ascend (BACK/LEFT), 2 leave. Handlers return
 * -1 to let stock handle the event, anything else to consume it.
 * X70_MENU_INACTIVE is sent to every custom item when a dispatch happens
 * while none of them is on screen (snap-focus drops its staged editor).
 * Page keys use stock single-row cursor dispatch: 5 UP / 4 DOWN, count 1. */
#define X70_MENU_INACTIVE (-1)

struct x70_menu_item;
struct x70_menu_qtile_value { unsigned int primary, secondary; };
#define X70_MENU_ARTWORK_LAYOUT_MAGIC 0x58415254u
enum x70_menu_icon_role { X70_MENU_ICON = 1, X70_QTILE_ICON = 2 };
struct x70_menu_artwork_caption {
    struct x70_text_resource resource;
    const struct x70_menu_item *item;
};
struct x70_menu_artwork {
    const struct x70_menu_item *item;
    const char *option; /* null identifies the setting itself */
    unsigned int role, resource, caption;
};
#define X70_MENU_ARTWORK(name) const struct x70_menu_artwork name \
    __attribute__((used, aligned(4), section(".x70mod.menu_artwork")))

typedef int (*x70_menu_event_fn)(const struct x70_menu_item *item, int event);
typedef void (*x70_menu_draw_fn)(const struct x70_menu_item *item);
typedef void (*x70_menu_icon_fn)(int y, int selected);
/* Icon of choice `index` in its option popup, top-left at overlay x/y (the
 * stock popup icon column, LCD x=300; names then start at LCD x=350). */
typedef void (*x70_menu_choice_icon_fn)(const struct x70_menu_item *item, unsigned int index,
                                        int x, int y, int selected);
/* Stock operation notifications use codes at or above this boundary. */
#define X70_MENU_KEY_NOTIFICATION_MIN 0x300u
/* The level sensor reports each change of camera orientation (its modes 1
 * to 4) as one of these codes (service_sampling_task); no button sends them. */
#define X70_MENU_KEY_ORIENTATION_FIRST 0x200u
#define X70_MENU_KEY_ORIENTATION_LAST 0x203u
/* Observe native tree row availability before its palette is selected.
 * Status 2 is disabled; this callback does not alter drawing or input. */
extern void (*x70_menu_row_status_observer)(int status);
/* Optional observer after stock event decoding, before menu routing. It
 * receives normalized code, operation identity and phase, including stock
 * completion notifications. It must return promptly and never consume keys.
 * A temporary owner saves/restores the previous pointer and may chain it. */
extern void (*x70_menu_input_observer)(unsigned int, unsigned int, unsigned int);
/* Post one callback to the UI task; -16 means the bounded queue is full.
 * The callback must not block. No physical key is dispatched. */
int x70_menu_post(void (*callback)(void));
/* Called from a posted callback that delivers the photographer's own input,
 * such as a touch the menu keeps from stock: stock counts this post as
 * activity, as it does a key, and restarts AUTO POWER OFF and the timer that
 * dims the screen. Any other post is the menu's own work (menu/activity). */
void x70_menu_post_is_input(void);
/* Continue a UILIB draw-work chain through the UI task. After a successful
 * post, a UILIB producer sleeps one RTOS tick to admit lower-priority USB
 * work. Timer/ISR producers and other task contexts do not sleep. */
int x70_menu_post_continuation(void (*callback)(void));
#define X70_MENU_KEY_PRESS 0u
/* Raw UI key of a custom screen: key 1 OK, 2 UP, 3 DOWN, 4 LEFT, 5 RIGHT,
 * 9 BACK; phase 0 press, other non-zero phases repeat (release is
 * swallowed by the library). Return -1 for the default mapping below,
 * X70_MENU_KEY_TO_STOCK(code) to pass to stock, or another value to consume. */
typedef int (*x70_menu_input_fn)(const struct x70_menu_item *item, unsigned int key, unsigned int phase);
/* An input or activate return value: pass the key on to stock rewritten as
 * `code` (0..63), its repeats and release too (e.g. OK sent on as BACK). */
#define X70_MENU_KEY_TO_STOCK(code) (-0x100 - (int)(code))

/* A stock six-row card. Include menu/card-pages in mod.json in addition to
 * the root binding. A null title uses the opening item's label. Any page
 * without a draw callback can also be presented by another list presenter
 * (x70_menu_page_present). */
typedef const char *(*x70_menu_value_text_fn)(const struct x70_menu_item *item);
struct x70_menu_page {
    const char *title;
    x70_menu_value_text_fn title_text; /* current opener/context is available */
    /* Initial child key on descent; -1 leaves stock selection unchanged.
     * Redraw and BACK retain the native cursor. */
    int (*initial_key)(const struct x70_menu_item *item);
    /* Optional: a Focal component that lays out the whole page, its title,
     * keys and any screens it pushes, in place of the page's row list. The
     * Focalized UI menu style declares it; the stock style lists the page's
     * declared rows as before. */
    void (*body)(const struct x70_menu_page_body_props *props);
    /* Nonzero: the rows have no icon column; labels start at the row's x,
     * as on the stock FILM SIMULATION BKT page. */
    int plain_rows;
};
/* Dynamic catalog, indices 0..count-1; no stock setting writes. Current
 * returns -1 if unset. Labels must remain valid through the draw pass. */
struct x70_menu_choices {
    unsigned int (*count)(const struct x70_menu_item *item);
    const char *(*label)(const struct x70_menu_item *item, unsigned int index);
    int (*current)(const struct x70_menu_item *item);
    void (*apply)(const struct x70_menu_item *item, unsigned int index);
    /* Optional: 0 dims the value in the popup and refuses OK on it (apply
     * is not called), e.g. a distance outside the lens's focus range. */
    int (*allowed)(const struct x70_menu_item *item, unsigned int index);
    /* Optional preview transaction for catalogs whose effects span more state
     * than the visible choice index. On X-Processor Pro this body calls
     * checkpoint when saving the open value, then restore on DISP/BACK instead
     * of applying the saved index. Supply both or neither. */
    void (*checkpoint)(const struct x70_menu_item *item);
    void (*restore)(const struct x70_menu_item *item);
    /* Optional: the value was committed with index chosen. On X70 right after apply at
     * SET; on the X-Processor bodies, which apply on every cursor move, at MENU/OK. */
    void (*commit)(const struct x70_menu_item *item, unsigned int index);
};
typedef unsigned int (*x70_menu_resource_fn)(const struct x70_menu_item *item);
/* Notification only: a logical choice index, or -1 for an unset entry value.
 * The consumer owns any preview effects and their restoration. */
typedef void (*x70_menu_staged_fn)(const struct x70_menu_item *item, int index);
#define X70_MENU_BITMAP(index) ((255u << 24) | (index))

struct x70_menu_item {
    struct x70_menu_node *parent;   /* stock node to extend */
    int key;                        /* child row key, unique within parent */
    const char *label;              /* ASCII row label */
    x70_menu_value_text_fn label_text; /* optional live row label, e.g. a shared position editor */
    const char *short_label;        /* optional, for compact slots (control ring wheel); null uses label */
    x70_menu_icon_fn icon;          /* optional bound-stock-row icon callback, front OSD bank */
    unsigned int rows;              /* rows of the item's own screen (custom) */
    x70_menu_event_fn event;        /* custom screen; null for a choice item */
    x70_menu_draw_fn draw; /* mounted live overlay only; no event/page late painter */
    /* Choice item: an X70_SETTING_ENUM value and its names. */
    struct x70_settings_file *file;
    volatile int *value;
    const struct x70_setting_choice *choices;
    const char *const *choice_labels;  /* display names; null: upper-cased names */
    void (*changed)(int value);
    /* Parent-row action: MENU/OK or RIGHT pressed on this row in its parent
     * list (taken from the UI packet, before stock policy), or a direct
     * cursor dispatch of 0x10/10/11, calls activate with 0x10 (or that
     * event) instead of descending into the row's node. Return -1 to let
     * stock proceed; X70_MENU_KEY_TO_STOCK(code) passes a raw key to stock
     * rewritten (direct cursor dispatch still consumes the event); any
     * other value consumes the key. Stock handles redraw and teardown for
     * keys passed onward. */
    x70_menu_event_fn activate;
    /* Optional raw keys while the item's own screen is shown, before the
     * cursor-event mapping (which folds RIGHT into OK and LEFT into BACK
     * and drops repeats other than UP/DOWN). */
    x70_menu_input_fn input;
    /* Optional icons for a choice item's values in its popup. */
    x70_menu_choice_icon_fn choice_icon;
    /* Page rows name their opening item, e.g. .parent_item = &my_page.
     * Use either parent (stock root) or parent_item, never both. Keys order
     * siblings and must remain unique within each parent. */
    const struct x70_menu_item *parent_item;
    const struct x70_menu_page *page;
    unsigned int icon_resource;       /* stock caption/bitmap resource or FONT_ICON glyph */
    x70_menu_resource_fn icon_resource_fn; /* optional live row icon, e.g. a checkbox */
    const char *value_label;           /* optional right-aligned ASCII value */
    x70_menu_value_text_fn value_text; /* dynamic value; overrides value_label */
    /* Open one standalone .page declaration from several rows. The target
     * has neither parent nor parent_item; aliases retain their row descriptor.
     * context and opener are installed before visibility/title callbacks. */
    const struct x70_menu_item *open_page;
    unsigned int context;
    int (*visible)(const struct x70_menu_item *item); /* null/all, 0/hidden */
    const struct x70_menu_choices *dynamic_choices; /* up to 999 entries */
    unsigned int value_resource; /* nonzero resource takes precedence over text */
    x70_menu_resource_fn value_resource_fn; /* 0 falls back to ASCII value */
    /* Maximum dynamic choice count, required when dynamic_choices is set.
     * Static arrays are counted by the linker; leave zero or name their
     * exact count. The text pool reserves this declaration once, including
     * when the live list starts empty. Counts exceeding it are rejected. */
    unsigned int choice_capacity;
    /* Identical value catalog shared with another declaration: count,
     * labels, icons and availability match; current/apply remain independent.
     * The target is not an alias. The linker validates the shared catalog. */
    const struct x70_menu_item *choice_values;
    /* Native caption/icon resource for a dynamic value; zero uses the
     * ordinary choice-name resource. It must remain valid through drawing. */
    unsigned int (*choice_resource_fn)(const struct x70_menu_item *, unsigned int);
    /* Rectangle callback storage, one vector per label / declared choice.
     * Geometry is fixed for that declaration; colors stay theme-restyled. */
    struct x70_bitmap_rectangles *icon_bitmaps, *choice_bitmaps;
    /* Accepted stock Apply while the popup moves; committed storage and SD
     * stay untouched until SET. BACK reports the committed index on entry.
     * These callbacks never cause the library to apply a stock setting. */
    x70_menu_staged_fn staged_changed, staged_discarded;
    /* Optional Fn side-column resource, independent of the full choice name.
     * key is the logical choice index, including X70_MOD_VALUE_BLANK for
     * the hidden fallback. Return stock bitmap or permanent text resource;
     * zero keeps the ordinary name. Q and ordinary popups do not consult it. */
    unsigned int (*fn_column_resource)(const struct x70_menu_item *item, unsigned int key);
    /* A static, context-free choice nested on a page may also be assigned in
     * Q/Fn. Its value/apply callbacks must not depend on the active page. */
    unsigned int q_context_free;
    /* Optional direct Fn press action, called once at native activation in
     * the UI task. No automatic popup, staging, value write, save or redraw.
     * Q retains its choices. An action-only declaration needs no menu node
     * or Q records; enroll it through resources/qfn-menu. */
    void (*fn_action)(const struct x70_menu_item *item);
    /* Stable controls.function action identity for shared Fn assignment storage.
     * The XPP menu library maps this ID to one declared direct Fn action. */
    unsigned int fn_action_identity;
    /* Q support and option identities live here, never in assets.json.
     * Static choices use their stable .name. Fixed dynamic sets declare one
     * name per choice_capacity; open catalogs supply a total qtile renderer. */
    unsigned int q_assignable;
    const char *const *option_names;
    /* Stable value names for an open catalog; used by saved control bindings. */
    const char *(*choice_name)(const struct x70_menu_item *, unsigned int index);
    void (*qtile_value)(const struct x70_menu_item *item, unsigned int index,
                        struct x70_menu_qtile_value *value);
    /* Nonzero: a label-only section heading, shown in stock's disabled style;
     * the cursor skips it. No choices, page or action. */
    unsigned int heading;
    /* Shown in stock's disabled style; preserves the current value. */
    int (*disabled)(const struct x70_menu_item *item);

    /* Optional physical-button trigger lifetime; fn_action supplies a tap
     * when invoked without a physical press/release pair. */
    void (*trigger_phase)(const struct x70_menu_item *, enum x70_trigger_phase, unsigned int key);
    unsigned int trigger_hold;
    /* Replace the stock row with this key in its existing position. Its
     * stock policy becomes unreachable; visibility belongs to this item. */
    unsigned int replace_stock;
    /* X70_MENU_AFTER(stock key): place this row directly after that stock row
     * instead of after all stock rows. Items naming the same stock row follow
     * it in key order. 0 appends, as before. */
    int after;
    /* Optional explanation of this item's choices. Focalized UI presents the
     * choices as a sheet titled with the label and shows this text below
     * them. Stock-drawn menus do not show it. */
    const char *choice_description;
    /* Nonzero: this record stands in stock's menus for that node of the
     * menu tree (lib/menu-tree), and the build wrote it. The stock menu
     * provider passes over its row, which the tree lists as the node. */
    unsigned int tree_node;
    /* Native close ownership for this choice. Zero keeps MOD_RAM behavior;
     * WRAPPED_STOCK names the stock setting whose input-copy close must run.
     * Installed with the live source, never with the identity placeholder. */
    struct x70_mod_setting_native_transaction native_transaction;
};
#define X70_MENU_AFTER(stock_key) ((stock_key) + 1)

/* Every declaration owns permanent settings state. Its stable name is the C
 * identifier passed to X70_MENU_ITEM: renaming it orphans saved Q/Fn and SD
 * references. The assigned numeric id is private to this image. */
struct x70_menu_setting_declaration {
    const struct x70_menu_item *item;
    struct x70_mod_setting_binding *binding;
    const char *name;
    /* The owning mod's feature key (mod.json "feature"); 0 for libraries and
     * mods without one. A hidden feature's items are not shown. */
    unsigned int feature;
};
#define X70_MENU_SETTINGS_LAYOUT_MAGIC 0x58534d54u
#ifdef FM_FEATURE_KEY
#define X70_MENU_FEATURE FM_FEATURE_KEY
#else
#define X70_MENU_FEATURE 0u
#endif
#define X70_MENU_ITEM(name, kind) X70_MENU_ITEM_OF_FEATURE(name, kind, X70_MENU_FEATURE)
/* X70_MENU_ITEM owned by an explicit feature; 0 is always shown. */
#define X70_MENU_ITEM_OF_FEATURE(name, kind, feature) \
    X70_MENU_ITEM_KIND(name, kind); \
    extern const struct x70_menu_item name; \
    static struct x70_mod_setting_binding x70_menu_setting_##name; \
    static const struct x70_menu_setting_declaration x70_menu_declaration_##name \
    __attribute__((section(".x70mod.menu_settings"), used, aligned(4))) = \
        { &name, &x70_menu_setting_##name, #name, (feature) }; \
    const struct x70_menu_item name \
    __attribute__((section(".x70mod.menu_items"), used, aligned(4)))
/* lib/features: nonzero while the feature is hidden (absent: none). */
int fm_feature_hidden(unsigned int key) __attribute__((weak));
/* Nonzero while lib/features hides any feature; 0 in an image without it. */
int FM_Menu_anyFeatureHidden(void);
/* Shown: the item's own .visible and its feature not hidden. */
int x70_menu_item_shown(const struct x70_menu_item *item);
/* Its feature (lib/features) is not hidden. */
int x70_menu_item_shown_by_feature(const struct x70_menu_item *item);
/* lib/features, after the hidden set changes: a replaced stock row whose
 * item's feature is hidden shows the stock row again. */
void x70_menu_features_changed(void);
/* The .visible callback of a declaration that is never displayed. */
int x70_menu_never_visible(const struct x70_menu_item *item);
/* The native menu cursor's active word, at this body's offset (x70_menu_abi.h).
 * For code that sees menu_cursor through the X70 stock struct, whose offset
 * differs on other bodies. */
int x70_menu_cursor_active(void);
/* REC (UI mode 3) with no native menu open (menu_cursor.active_1368 zero). */
int x70_menu_rec_without_active_menu(void);
/* Declare after X70_MENU_ITEM(name, kind) for an item that is never displayed (it
 * only replaces a stock row or stores a shared choice catalog). Its .visible
 * must be x70_menu_never_visible; the walkthrough compiler rejects any other
 * callback, then requires no row, picker or choice of the item itself. */
#define X70_MENU_NEVER_SHOWN(name) \
    static const unsigned int x70_menu_never_shown_##name[2] \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_never_shown"))) = \
        { (unsigned int)&(name), __builtin_offsetof(struct x70_menu_item, visible) }
/* Declare after X70_MENU_ITEM(name, kind) once per choice slot (choice_capacity
 * records) for an item whose choices exist only when another linked object
 * does. provider is that object's address: an absent weak symbol links to
 * zero, and that choice is never offered. The item's count callback must
 * return the number of non-zero providers; the walkthrough compiler requires
 * exactly that many choices instead of the text capacity. label is the
 * choice's caption, so walkthroughs can tell which choices a build offers;
 * the record is unloaded and adds no image bytes. */
struct x70_menu_linked_choice { unsigned int item, provider, slot; char label[20]; };
#define X70_MENU_LINKED_CHOICE(name, slot, provider, label) \
    static const struct x70_menu_linked_choice x70_menu_linked_choice_##name##_##slot \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_linked_choices"))) = \
        { (unsigned int)&(name), (unsigned int)(provider), (slot), label }
/* An additional record for a choice that hides the others when this object
 * is linked. The count callback must then return one. */
#define X70_MENU_LINKED_EXCLUSIVE_CHOICE(name, slot, provider, label) \
    static const struct x70_menu_linked_choice x70_menu_linked_exclusive_##name##_##slot \
    __attribute__((used, aligned(4), section(".x70mod.walkthrough_linked_choices"))) = \
        { (unsigned int)&(name), (unsigned int)(provider), (slot) | 0x80000000u, label }

unsigned int x70_menu_item_setting(const struct x70_menu_item *item);
unsigned int x70_menu_item_value_resource(const struct x70_menu_item *item);
/* Permanent native row-label resource, including rows currently hidden. */
unsigned int x70_menu_item_label_resource(const struct x70_menu_item *item);
/* Full choice caption; independent of the parent/card value summary. */
unsigned int x70_menu_choice_resource(const struct x70_menu_item *item, unsigned int index);
/* Rebuild a dynamic declaration's native choice rows before a Q/Fn read. */
int x70_menu_refresh_choices(const struct x70_menu_item *item);
/* Build a parentless choice declaration for a native Fn picker. The caller
 * owns the node; choice storage and the setting identity remain declaration-owned. */
int x70_menu_build_choice_popup(const struct x70_menu_item *item, struct x70_menu_node *node);
const struct x70_menu_artwork *x70_menu_artwork_find(const struct x70_menu_item *item, int option, unsigned int role);
unsigned int x70_menu_artwork_icon(const struct x70_menu_item *item, int option,
                                     unsigned int role);
unsigned int x70_menu_artwork_caption(const struct x70_menu_item *item, unsigned int role);
const char *x70_menu_artwork_caption_text(const struct x70_text_resource *resource);
void x70_menu_qtile_value(const struct x70_menu_item *item, unsigned int index,
                          struct x70_menu_qtile_value *value);
/* Explicit text template, useful for bounded labels; values retain full
 * menu names. Long/dynamic production labels should supply fitted artwork. */
void x70_menu_qtile_choice_text(const struct x70_menu_item *item, unsigned int index,
                                struct x70_menu_qtile_value *value);
/* The declaration whose popup, page or screen stock's menu has open, or null. */
const struct x70_menu_item *x70_menu_internal_active_item(void);
/* Logical popup index, independent of hidden physical records; -1 off popup. */
int x70_menu_choice_index(const struct x70_menu_item *item);

/* Bindings (lib/menu-*): one per extendable stock node. A binding that
 * keeps stock_rows = 0 replaces the node's rows with its mod rows (the stock
 * children and their screens become unreachable). */
#define X70_MENU_EXTRA 4      /* default mod rows an appending binding allows */
struct x70_menu_binding {
    struct x70_menu_node *node;
    const struct x70_menu_child *stock_children;
    const struct x70_menu_record *stock_records;
    unsigned int stock_rows;             /* stock rows kept, in order; 0 replaces */
    struct x70_menu_child *children;     /* stock_rows + capacity + 1 */
    struct x70_menu_record *records;     /* stock_rows + capacity */
    unsigned int ui_modes;               /* bit per frame_policy.field_ce08 mode */
    unsigned int capacity;               /* mod rows this binding accepts */
    const struct x70_menu_item **items;  /* capacity entries */
    /* Nonzero: the stock rows have no icon column (BUTTON/DIAL SETTING).
     * Mod labels start at the row's x and values right-align to the stock
     * value column, as on card pages. */
    unsigned int plain_rows;
    /* Optional stock picker whose page (value_20) the binding's own choice
     * rows take, where the parent's page is a list, not a picker (RAW
     * CONVERSION); 0 keeps the parent's. */
    const struct x70_menu_node *choice_template;
    /* Optional: called on the UI task after lib/menu opens one of the
     * binding's own rows, for a stock list that tracks its open picker in
     * its own state (RAW CONVERSION). */
    void (*picker_opened)(const struct x70_menu_item *item);
    unsigned int added;
    /* Optional display order: row keys (stock or mod) listed first, in this
     * order; rows not listed follow in their usual order. Keys absent from
     * the node are skipped. Rows keep their nodes, records and policies;
     * only their positions change. Set before x70_menu_bind. */
    const int *order;
    unsigned int order_count;
    /* Nonzero: stock's saved-row probe for this list cannot take a mod row's
     * key (AF/MF SETTING then ascends to the tab list instead of closing), so
     * lib/menu reports no saved row. Elsewhere stock restores the cursor to
     * the saved row, mod or stock. */
    unsigned int no_saved_mod_row;
    /* Nonzero: the stock list shows no row values (stock's records carry
     * word 0 = 0; RAW CONVERSION), and its mod rows show none either. */
    unsigned int no_row_values;
    /* Nonzero: the stock rows have no icon column, so mod labels start at
     * the row's x. Unlike plain_rows, row values are unaffected. */
    unsigned int plain_labels;
};
/* Declare after each binding definition: the link checks that the mod rows
 * linked under its node fit its capacity (decomp/tools/mod_menu_rows.py), so
 * an overfull binding fails the build instead of refusing rows at boot. */
#define X70_MENU_BINDING_CHECKED(binding) \
    static const struct x70_menu_binding *const binding##_checked \
    __attribute__((used, section(".x70mod.menu_binding_refs"))) = &(binding)
void x70_menu_bind_stock_rows(struct x70_menu_binding *binding);
void x70_menu_bind(struct x70_menu_binding *binding);

/* Optional styling scope around the library's own drawing of mod row
 * labels, icons and choice popups (not custom screens): called with 1
 * before and 0 after, so a menu theme restyles them as stock rows. Set by
 * one mod (menu-theme) at init. */
extern void (*x70_menu_style_scope)(int enter);

/* Status words for tests and diagnostics. */
extern unsigned int x70_menu_status;     /* bit 0 duplicate key/setting, 1 rows overflow,
                                         * 2 item table full, 3 missing card backend,
                                         * 4 no vacant page slot/invalid page */

/* Shared overlay bank and native menu redraw request. */
#define X70_MENU_BANK 1
void x70_menu_redraw(void);
/* Request one redraw after this choice popup returns to its selected owner
 * row. Call from a choice's changed callback; the snapshot hook discards the
 * request if the popup leaves by another route. Returns 1 when queued. */
int x70_menu_redraw_after_choice_close(const struct x70_menu_item *item);
/* Row-icon fill in the stock plate form: knockout 0 paints in the row
 * label's color (stock #949494, black on the selected band), 1 in the row
 * background, so the symbol reads as cut out of the plate. Overlay
 * coordinates. A menu theme sets x70_menu_icon_style to give both its own
 * colors; without one, stock palette fills are used. */
void x70_menu_icon_fill(int x0, int y0, int x1, int y1, int selected, int knockout);
extern void (*x70_menu_icon_style)(int x0, int y0, int x1, int y1, int selected, int knockout);
/* Nonzero while a card page draws its value column's backing (stock C1's
 * 0xff0002f0 plate behind each value cell). A menu theme paints it in the
 * page's own list color: it is chrome, not a surface of its own. */
extern volatile unsigned int x70_menu_value_backing;
/* Re-evaluate visible rows of the current card, preserving the selected
 * declaration where possible. redraw also refreshes. Empty cards ascend. */
void x70_menu_refresh(void);
/* A setting changed on the open stock page other than through its rows (a
 * callback posted after the row's own choice). Stock works out which rows are
 * available only when the cursor enters a page: have it do so again, then
 * redraw. The cursor and the scroll position stay. UI task only. */
void x70_menu_update_availability(void);
/* UI-task presentation scope: another list presenter (Focalized UI) shows a page
 * itself. Present installs the opener before visibility/value callbacks,
 * without moving the native cursor. Enter returns 0 or a negative error;
 * end must match the top scope and sends the page's event handler
 * X70_MENU_INACTIVE. Refresh still belongs to this library and never posts
 * a native draw while a scope is held, so the page's dialogs and keyboard
 * (lib/menu-dialog, lib/text-entry) keep their state for the presenter to
 * draw. A page is presentable when it declares rows or a body that lays it
 * out, and neither it nor a row paints itself (.draw), which only stock's
 * card can show. A page whose rows are all hidden opens empty. */
int x70_menu_page_presentable(const struct x70_menu_item *opener);
int x70_menu_page_present(const struct x70_menu_item *opener);
int x70_menu_page_present_end(const struct x70_menu_item *opener);
/* The presenter's focused row on the top presented page. */
void x70_menu_page_present_focus(const struct x70_menu_item *row);
/* The row a page's input and activate act on: the presenter's focus inside
 * a scope, stock's cursor row outside one; null for none. */
const struct x70_menu_item *x70_menu_page_focus(void);
unsigned int x70_menu_page_presentation_generation(void);
/* 1 while another presenter shows a page (a scope is held): its dialogs and
 * keyboard draw there, never in a stock scene. */
int x70_menu_page_presenting(void);
/* Optional: called whenever x70_menu_redraw refreshes a presented page, or
 * x70_menu_close closes the menu (x70_menu_closing), from the task that did
 * (a dialog or keyboard opened or closed, a card operation finished), so the
 * presenter draws its next frame or follows the close. */
extern void (*x70_menu_page_presentation_observer)(void);
unsigned int x70_menu_page_context(void);
const struct x70_menu_item *x70_menu_page_opener(void);
/* A presenter runs a row's activate (MENU/OK or RIGHT on the row) inside
 * the current scope and does what the result asks. */
enum x70_menu_activation {
    X70_MENU_ACTIVATION_OPEN,  /* -1 or no activate: open the row's page, if any */
    X70_MENU_ACTIVATION_DONE,  /* consumed; rows and values may have changed */
    X70_MENU_ACTIVATION_KEY,   /* act on raw key *key as if pressed (9 BACK) */
    X70_MENU_ACTIVATION_CLOSE, /* the row closed the menu (x70_menu_close) */
};
enum x70_menu_activation x70_menu_activate(const struct x70_menu_item *row,
                                           unsigned int *key);
/* x70_menu_close's keys are still on their way to stock. */
int x70_menu_closing(void);
/* A native editor, dialog or canvas currently owns the card's presentation. */
int x70_menu_page_suspended(void);
/* The item node a mod row descends into (for menu_cursor comparisons). */
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item);
int x70_menu_item_active(const struct x70_menu_item *item);

/* Live-view overlay: while open and no menu is active, the late overlay pass
 * calls item->draw(item) and every physical/scanner code below
 * X70_MENU_KEY_NOTIFICATION_MIN goes to
 * item->input(item, key, phase) first (-1 passes it to stock unchanged;
 * X70_MENU_KEY_TO_STOCK(code) passes a menu key 0..9 to stock rewritten, its
 * repeats and release too; a taken press swallows its repeats and release,
 * including AE/AF-LOCK 0x211).
 * Stock operation notifications at X70_MENU_KEY_NOTIFICATION_MIN and above
 * pass through. Inside a menu the existing routing wins. Open fails (-1)
 * without a draw callback. */
int x70_menu_overlay_open(const struct x70_menu_item *item);
/* Use stock's film-picker canvas over live view: hide shooting information
 * while the overlay supplies its own content. Closing restores the full
 * stock live-view scene. Menu routing still wins while a menu is active. */
#define X70_MENU_OVERLAY_HIDE_INFO 1u
int x70_menu_overlay_open_flags(const struct x70_menu_item *item, unsigned int flags);
void x70_menu_overlay_close(void);
/* Nonzero while item is the mounted overlay, also while a menu covers it. */
int x70_menu_overlay_shows(const struct x70_menu_item *item);
/* Request stock key dispatch to ascend descendants and close the list for
 * live view, including stock's display teardown. Call from the UI task
 * (a key handler or item callback); the queue runs after the callback
 * returns. While stock's list is not open, the presenter showing the menu
 * over live view closes it instead (x70_menu_presenter_close). Returns 0
 * when queued/already inactive, -1 for an unsupported record state or queue
 * failure. No mod redraw is posted while closing. */
int x70_menu_close(void);
/* Optional: closes the menu a presenter shows while stock's list is not
 * open; returns as x70_menu_close does. */
extern int (*x70_menu_presenter_close)(void);
/* MENU passed onward by a dismissed live overlay. Return 1 when the
 * presenter took the press, or 0 to continue the stock key route. */
extern int (*x70_menu_presenter_return)(void);
/* Optional: 1 while a presenter shows a screen (its menu or Q) over live
 * view, opening and closing included, where stock's list is not open
 * (x70_menu_cursor_active is 0). */
extern int (*x70_menu_presenter_open)(void);
int x70_menu_overlay_active(void);
/* Register the single screen-drawing takeover owner. The callback receives
 * the overlay scene ID and returns nonzero when stock's draw callback should
 * be skipped for that scene. Register from an init; a different second owner
 * is rejected. */
int x70_menu_takeover_register(int (*claims)(unsigned int event));
/* Whether the registered takeover owner claims overlay scene `event` now
 * (0 without an owner). Touch consumers ask before acting on a stock menu
 * the owner draws and handles itself. */
int x70_menu_takeover_claims(unsigned int event);
/* The takeover owner stopped drawing stock's menu scenes. When its claim was
 * the last thing to draw stock's scene and stock's menu is still open,
 * stock draws that scene again: its render under the claim left the panel
 * without it. Returns 1 when a redraw was posted. */
int x70_menu_takeover_released(void);

/* Ordered handlers for the stock selection-tree calls and the Q grid (event
 * 0xad, mode 0, drawn by stock's four-column painter). before_stock returns
 * nonzero to handle the draw and skip stock; after_stock runs after it, with
 * stock_drawn telling whether overlay_draw_selection_tree ran. Both run at
 * every list call site except the selection panel's background pass under a
 * popout (X70 1.10 0x19ff154), where only resolve_parent runs, in
 * registration order, each receiving the previous result: it maps a leased
 * card root to the stock list drawn under the card. Register from an init. */
struct x70_menu_selection_tree_handler {
    int (*before_stock)(unsigned int event, unsigned int mode);
    void (*after_stock)(unsigned int event, unsigned int mode, int stock_drawn);
    unsigned int (*resolve_parent)(unsigned int event, unsigned int mode);
};
int x70_menu_selection_tree_register(const struct x70_menu_selection_tree_handler *handler);

/* The list currently being queried by UILIB, otherwise the live cursor node.
 * Row callbacks must use this for context shared with Q/Fn, since a child
 * cursor can be active while stock paints its saved parent report. */
const struct x70_menu_node *x70_menu_list_node(void);

/* The SHOOTING MENU's list, also beside an option popup and under tab focus.
 * Rows hidden there stay stock elsewhere. */
int x70_menu_in_shooting_menu(void);

/* Retire a cached object handle through stock's deferred bank pass. */
void *x70_menu_retire_handle(void *handle, unsigned int kind);

/* The mod item shown as raw row `row` of a bound stock node, or null for
 * stock rows and unbound nodes (for hooks in stock row drawing). */
const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int row);
/* Link-validated static count or dynamic declared maximum; zero without
 * choices or for an item outside the linked declarations. */
unsigned int x70_menu_choice_capacity(const struct x70_menu_item *item);

/* Native resource ids for the label and choice icon. The settings adapter
 * can attach these to its permanent text resources without pool allocation. */
unsigned int x70_menu_item_bitmap(const struct x70_menu_item *item);
unsigned int x70_menu_choice_bitmap(const struct x70_menu_item *item, unsigned int index);


#endif
