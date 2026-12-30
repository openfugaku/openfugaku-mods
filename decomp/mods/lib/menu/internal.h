/* Private lib/menu interface. Public consumers include x70_menu.h. */
#ifndef X70_MENU_INTERNAL_H
#define X70_MENU_INTERNAL_H
#include <string.h>
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_log.h"
#include "x70_resources.h"
#include "x70_text.h"
#include "x70_lifetime.h"
#include "ui/record/frame_policy.h"
/* Card redraw event: stock command 0x137 posts its scene (X70 0x116) ORed
 * with 0x4000 (per-target layout field). */
#define CARD_REPLAY_EVENT X70MOD_CARD_EVENT_PLAYBACK_REPLAY_ID

#define MAX_ITEMS X70_MENU_DECLARED_ITEMS
#define MAX_ROWS 80
#define MAX_CHOICES 999 /* One hidden blank shares the native cursor's 1,000 flag slots. */
#define LARGE_CHOICES 2
/* Every stock page a library extends: eleven exist. A binding past the limit
 * is refused at boot (x70_menu_status), never dropped unseen. */
#define MAX_BINDINGS 16
#define REDRAW 2  /* playback_post_event_41e9: overlay redraw */

int x70_menu_internal_posted(unsigned int code, unsigned int argument);
/* x70_menu_post's packet, whether or not its slot is still published. */
int x70_menu_internal_is_post(unsigned int code, unsigned int argument);
/* Sends each published post's packet again (menu_input_boot). */
void x70_menu_internal_resend_posts(void);

extern const struct x70_menu_item __x70_menu_items_start[], __x70_menu_items_end[];
extern unsigned char ov48b_palette[];
extern unsigned char ov48b_halfwords[];
/* ov48b_palette_config (ov48b_state.h): cached-object repaint policy. */
struct menu_palette_cache { unsigned char reserved[0x44]; int reuse_disabled; };
/* Narrow views from app/connectivity/ptp/playback_runtime.h. Keep the
 * already-sequenced native redraw packet and its sender identifier together. */
struct menu_redraw_packet {
    unsigned short identifier;
    unsigned char sequence, reserved;
    unsigned int size, payload[2];
};
struct menu_redraw_identifier { unsigned short value; };
extern struct menu_redraw_identifier playback_last_event;
extern struct x70_menu_node *menu_tree_roots[];
extern const unsigned int x70_menu_card_backend __attribute__((weak));
extern int ov48u_panel_font;

/* Narrow views of ov48b object lists (app/ui/render/ov48b_state.h). */
struct menu_text_object {
    unsigned int next;
    int handle;
    unsigned int identifier;
    unsigned char reserved_0c[0x3c - 0xc];
    unsigned int animated;
};
struct menu_object_list { struct menu_text_object *head, *tail; };
extern struct menu_object_list ov48b_object_lists[20];

struct key_event {
    unsigned int code;
    int unknown_4;
    unsigned short mods, pad_a;
    int unknown_c;
};
#define TRACE 16
#define TEXT_POOL 160
#define CHOICE_ICON_INDENT 49   /* names after a choice_icon: LCD 350 vs 295 */
#define TEXT_BLACK 0
#define TEXT_WHITE 7
#define LCD_X(x) ((x) * 9 / 8)
#define OVERLAY_X(lcd) ((lcd) * 8 / 9)
#define VALUE_RIGHT 696  /* anchor so ink ends at x=694, as stock values (IMAGE SIZE) */
#define POPUP_LEFT 255   /* left edge of a stock option popup */
enum { ROW_NORMAL, ROW_SELECTED, ROW_DIM };
#define ROW_HIDDEN 3
#define POPUP_SLOTS 7
#define LIST_X OVERLAY_X(167)  /* stock row labels start at LCD x=167 */
#define POPUP_X OVERLAY_X(295)
#define POPUP_ICON_X OVERLAY_X(300)
#define CARD_SLOTS 6
#define CARD_VALUE_RIGHT 654

extern struct x70_menu_node x70_menu_nodes[MAX_ITEMS];
#define X70_MENU_ROWS_LAYOUT_MAGIC 0x584d5257u
#define X70_MENU_BINDINGS_LAYOUT_MAGIC 0x584d4243u
extern const struct x70_menu_item **x70_menu_page_rows[MAX_ITEMS];
extern unsigned int x70_menu_page_count[MAX_ITEMS];
extern unsigned int x70_menu_page_return[MAX_ITEMS];
extern const struct x70_menu_item *x70_menu_page_openers[MAX_ITEMS];
extern unsigned int x70_menu_last_screen;
extern const struct x70_menu_item *x70_menu_items[MAX_ITEMS];
extern struct x70_menu_binding *x70_menu_item_binding[MAX_ITEMS];
extern unsigned int x70_menu_item_count;
extern struct x70_menu_binding *x70_menu_bindings[MAX_BINDINGS];
extern unsigned int x70_menu_binding_count;
extern unsigned int x70_menu_status;
extern unsigned int x70_menu_draws;
extern unsigned int x70_menu_card_draws; /* native page construction visits, not publication */
extern unsigned int x70_menu_swallowed_keys;
extern const struct x70_menu_item *x70_menu_overlay_item;
extern unsigned int x70_menu_overlay_swallowed[24];
extern unsigned int x70_menu_rewrite_keys;
extern unsigned char x70_menu_rewrite_code[10];
extern unsigned int x70_menu_popup_keys;   /* pressed in a choice popup, sent on as LEFT */
extern unsigned int x70_menu_popup_return;
extern unsigned int x70_menu_close_pending;
extern unsigned int x70_menu_trace[TRACE][3];
extern unsigned int x70_menu_trace_count;
extern int x70_menu_internal_dispatch_nested;

/* A pooled text id for item's label (choice -1) or a choice. A label
 * without its own bitmap takes item->icon_resource when icon is
 * X70_MENU_TEXT_ICON_RESOURCE; indent must fit a signed byte. */
#define X70_MENU_TEXT_ICON_NONE 0u
#define X70_MENU_TEXT_ICON_RESOURCE 1u
unsigned int x70_menu_internal_text_resource(const struct x70_menu_item *item, int choice, unsigned int icon, int indent);
unsigned int x70_menu_internal_choice_count(const struct x70_menu_item *item);
int x70_menu_internal_has_choices(const struct x70_menu_item *item);
void x70_menu_internal_choice_records(const struct x70_menu_item *item, struct x70_menu_record *record, unsigned int index);
int x70_menu_internal_stock_choices(const struct x70_menu_item *item);
int x70_menu_internal_stock_choice_key(int setting);
int x70_menu_internal_item_index(const struct x70_menu_item *item);
int x70_menu_internal_mode_allowed(const struct x70_menu_binding *binding);
const struct x70_menu_item *x70_menu_internal_current_page(void);
int x70_menu_internal_refresh_choices(const struct x70_menu_item *item);
void x70_menu_page_roots_sync(void);
int x70_menu_page_root_acquire(unsigned int index);
int x70_menu_page_slot_root(unsigned int root);
int x70_menu_page_roots_cursor_leased(void);
int x70_menu_page_roots_leave_closed(void);
int x70_menu_page_roots_stock_list(void);
int x70_menu_internal_prepare_open(const struct x70_menu_item *opener);
int x70_menu_internal_descend(const struct x70_menu_item *opener,
    int (*dispatch)(int,int,int,int),int event,int menu,int count,int extra);
const char *x70_menu_internal_choice_name(const struct x70_menu_item *item, unsigned int index);
int x70_menu_internal_choice_current(const struct x70_menu_item *item);
int x70_menu_internal_choice_allowed(const struct x70_menu_item *item, unsigned int index);
void x70_menu_internal_choice_select_current(const struct x70_menu_item *item);
int x70_menu_internal_choice_event(const struct x70_menu_item *item, int event);
int x70_menu_internal_page_event(const struct x70_menu_item *item, int event);
/* Inside the library events carry the stock values (X70_MENU_CODE); item
 * callbacks see the X70 values on every body. */
static inline int x70_menu_internal_api_event(int event)
{
    return event == X70_MENU_CODE(0x10) ? 0x10 : event == X70_MENU_CODE(0x11) ? 0x11 : event;
}
const struct x70_menu_item *x70_menu_internal_overlay_screen(void);
int x70_menu_internal_overlay_draw(void);
int x70_menu_internal_overlay_read(struct key_event *packet);
int x70_menu_internal_consume_key(unsigned int key, unsigned int phase);
int x70_menu_dispatch(int event, int menu, int count, int extra);
void x70_menu_post_event(unsigned int command, unsigned int size, const void *payload, int operation);
int x70_menu_report_destination(void);
/* Overlay: stock renderer's local menu report (ui_menu_collect_current_report).
 * Keep this interface separate from the real UI cursor and setting state. */
struct x70_menu_overlay_report {
    int result, owner, kind, setting, selection, entry_selection;
    int cursor, filtered, limit, page, parent;
};
extern const unsigned int overlay_event_table[];
/* Canvas host lifetime without a redraw during stock menu close. */
int x70_menu_internal_overlay_mount(const struct x70_menu_item *item, unsigned int flags);
int x70_menu_internal_overlay_unmount(const struct x70_menu_item *item);

/* Settings/value module: per-declaration identities and stock records. */
int x70_menu_internal_values_build(const struct x70_menu_item *item, struct x70_menu_node *node);
int x70_menu_internal_values_refresh(const struct x70_menu_item *item);
void x70_menu_internal_values_row(const struct x70_menu_item *item, int shown);
int x70_menu_internal_values_page_return(const struct x70_menu_item *page);

#endif
