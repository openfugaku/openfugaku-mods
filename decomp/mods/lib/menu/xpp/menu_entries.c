/* Mod settings in the X-T20 2.11's native Fn and Q menus (xpp_menu_entries.h).
 *
 * Path (traced on the graph board, 2026-11-02/03; xpro-lab menu-system.md):
 *   fn_button_press -> nonzero enters the menu state
 *   -> fn_open_chooser: switch on the button's FUNCx value
 *      -> fn_record_menu_open(table key) -> exe record (0x20, 1, key)
 *   -> the menu opens the table menu_table_by_key returns.
 * A button whose FUNCx is assigned to an entry opens key 8 (the IMAGE SIZE
 * strip, FUNCTION_PXL_TBL) with the chooser flag set; menu_table_by_key then
 * returns the entry's chooser, a copy of FUNCTION_PXL_TBL's header whose
 * property is the entry's. The stock menu code asks five functions about that
 * property; the hooks below answer for it and fall through for every other.
 * Labels are tagged words that osd_line_object_draw turns into text objects,
 * as are words that hold the address of an XPP_MENU_TEXT declaration.
 *
 * X70_MENU_ITEM declarations (lib/menu's X-T20 header) are a second way to declare
 * an entry: each item in section .x70mod.menu_items becomes an entry after the
 * XPP_MENU_ENTRY declarations, ordered by its .key, and is served by the same
 * tables, hooks and Fn/Q/SET-UP code. The item's fields are read through the
 * accessors below; nothing about it is cached in a stock table.
 *
 * Default identities for entry e (ordered by name); target headers may select
 * larger disjoint ranges, recorded in the target capacity facts:
 *   property 0x7f01 + 2e  (beyond every UI_SETP_*), its chooser's and Q popup's
 *   Q popup table ID 0x7f02 + 2e  (beyond every UI_MENU_TBLID_*)
 *   SET-UP option table ID 0x7f03 + 2e
 *   row key 0x7e - e  in the Fn and Q value lists (stock Fn values end at
 *     0x40, Q values at 0x23)
 *   Q item 0x7f10 + e  (UI_MENUCOM; stock items end below 0x100, and the Q
 *     item lookup 0x138b5f4 compares row keys and indexes nothing by item)
 * and to item page p (ordered by key): its row's item 0x7f10 + XPP_MENU_ENTRIES + p, its table ID
 * 0x7f40 + p.
 * None is stored in the camera: assignments are RAM bits and the stored FUNCx/QMENU
 * values stay stock. A card may keep them in FUJIMOD/SETTINGS.JSN through the
 * xpp_menu_assign* calls (lib/menu/xpp-assignments, XPP_MENU_ASSIGN_PERSIST). */
#include "x70mod.h"
#include "x70_menu.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_hidden.h"
#include "xpp_menu_settings.h"
#include "xpp_menu_lists.h"
#include "xpp_menu_row_key.h"
#include "xpp_menu_property.h"
#include "xpp_menu_context.h"
#ifdef XPP_MENU_RESET
#include "xpp_menu_reset.h"
#endif
#include "x70_resources.h"
#include <string.h>
#ifdef FM_XT20_STOCK_MENU
#include "xpp_menu_my_menu.h"
#endif

int x70_menu_never_visible(const struct xpp_menu_item *item)
{
    (void)item;
    return 0;
}

/* Menu indices and table IDs of the X-T20 2.11; a target header overrides them where its
 * body numbers them differently. */
#ifndef XPP_MENU_FN_PIXEL_KEY
#define XPP_MENU_FN_PIXEL_KEY 8         /* FUNCTION_PXL_TBL's table ID */
#endif
#ifndef XPP_MENU_FN_CHOOSER
#define XPP_MENU_FN_CHOOSER 0x208       /* the Fn chooser's menu index */
#endif
#ifndef XPP_MENU_QUICK_SCREEN_ID
#define XPP_MENU_QUICK_SCREEN_ID 2
#endif
#ifndef XPP_MENU_QUICK_POPUP
#define XPP_MENU_QUICK_POPUP 0x102      /* a Q popup's menu index */
#endif
#ifndef XPP_MENU_QUICK_COUNT            /* a Q popup's word 1: 5 on the X-T20 */
#define XPP_MENU_QUICK_COUNT(rows) 5
#endif
#ifndef XPP_MENU_SETUP_POPUP
#define XPP_MENU_SETUP_POPUP 0x34b      /* SAVE DATA SET-UP and its popups */
#endif
#ifndef XPP_MENU_SETUP_ROOT_POPUP     /* popups of rows on the SET-UP section list (x100f-212: 0x437) */
#define XPP_MENU_SETUP_ROOT_POPUP XPP_MENU_SETUP_POPUP
#endif
#ifndef XPP_SETUP_ROOT_OPTION_HEAD
#define XPP_SETUP_ROOT_OPTION_HEAD XPP_SETUP_OPTION_HEAD
#endif
#ifndef XPP_MENU_IQ
#define XPP_MENU_IQ 0x2e                /* the I.Q. page */
#endif
#ifndef XPP_MENU_PAGE_ID               /* item pages' table IDs; a target header may move them up for more entries */
#define XPP_MENU_PAGE_ID 0x7f40
#endif
/* The value pool: every entry's choices (rows, three resource records and a label each) are slots of one pool,
 * taken in entry order at the first lookup, count_of(e) per entry. A target header sizes it to its card (x100f-212);
 * the default holds XPP_MENU_VALUES for every entry, the old fixed tables. A card that declares more choices than
 * the pool holds refuses custom enrollment and restores the stock lists (STATUS_TOO_MANY). */
#ifndef XPP_MENU_ROW_LABEL_CALLER_LO    /* return addresses of the list's row-label draws; none: no row icon column */
#define XPP_MENU_ROW_LABEL_CALLER_LO 0
#define XPP_MENU_ROW_LABEL_CALLER_HI 0
#endif
#ifndef XPP_MENU_VALUE_POOL
#define XPP_MENU_VALUE_POOL (XPP_MENU_ENTRIES_MAX * 16)
#endif
/* Internal identities are target-selected so larger SD card selections keep
 * their properties, table IDs, row keys and byte-sized Fn/Q values disjoint. */
#ifndef XPP_MENU_ENTRY_PROPERTY
#define XPP_MENU_ENTRY_PROPERTY 0x7f01
#endif
#ifndef XPP_MENU_ENTRY_QUICK_ID
#define XPP_MENU_ENTRY_QUICK_ID 0x7f02
#endif
#ifndef XPP_MENU_ENTRY_SETUP_ID
#define XPP_MENU_ENTRY_SETUP_ID 0x7f03
#endif
#ifndef XPP_MENU_ENTRY_KEY
#define XPP_MENU_ENTRY_KEY 0x7e
#endif
/* The highest value a stock Fn or Q list row holds; a mod value at or below it would be taken for
 * that stock row. A target whose capacity could count down that far declares it. */
#ifndef XPP_MENU_STOCK_KEY_MAX
#define XPP_MENU_STOCK_KEY_MAX (XPP_MENU_ENTRY_KEY - XPP_MENU_ENTRIES)
#endif
enum {
    ENTRY_PROPERTY = XPP_MENU_ENTRY_PROPERTY, ENTRY_QUICK_ID = XPP_MENU_ENTRY_QUICK_ID,
    ENTRY_SETUP_ID = XPP_MENU_ENTRY_SETUP_ID,
    ENTRY_KEY = XPP_MENU_ENTRY_KEY, ENTRY_ITEM = XPP_MENU_ENTRY_ITEM,
    ASSIGNABLE_MAX = ENTRY_KEY - XPP_MENU_STOCK_KEY_MAX,   /* entries that can have an Fn/Q value */
    PAGE_ITEM = ENTRY_ITEM + XPP_MENU_ENTRIES, PAGE_ID = XPP_MENU_PAGE_ID,
    CUSTOM_SAVE_ID = 0x7f80,        /* + e: entry e's option table on EDIT/SAVE CUSTOM SETTING's slot page */
    LIST_PROPERTY = XPP_MENUCOM_PROPERTY,   /* UI_SETP_MENUCOM_ITEM: a list whose rows are menu items */
    PIXEL_CHOOSER_KEY = XPP_PIXEL_CHOOSER_KEY,   /* the key of UI_MENU_TBLID_UIMENUCOM_FUNCTION_PXL_TBL */
    TAG = XPP_TEXT_TAG,            /* label word: TAG | label index (the target's menu_layout.text_words) */
    TAG_MASK = XPP_TEXT_TAG_MASK,
    ICON_MASK = ~0xfffu,           /* icon ID word: ICON_MASK | id, id < 0x1000 */
    ICON_TAG = 0xffu << 24 | 0xf000, /* Q tile label: an icon ID no stock icon uses (stock 0xff0004xx..7xx) */
    OBJECT_RESOURCE = 0x4, OBJECT_TEXT = 0x8, OBJECT_TYPE = 0xc,
    ICON_OBJECT = XPP_OBJECT_ICON, TEXT_OBJECT = XPP_OBJECT_TEXT, MESSAGE_OBJECT = XPP_OBJECT_MESSAGE,
    OBJECT_LINE_PITCH = 0x30,      /* halfword: 30 on the film-simulation picker's texts */
    OBJECT_TEXT_ORIGIN = 0x10,     /* halfwords x, y of a text object's first line */
    DEFAULT_LINE_PITCH = 30, LINE_CAPACITY = 64,
    OBJECT_STYLE = 0x28, STYLE_WORDS = 6, /* +0x2a..+0x33 font sizes, +0x3c..+0x3f alpha and RGB */
    OBJECT_CENTER = 0x18,          /* halfwords x, y, then a second x, y copy */
    QUICK_SCREEN_ID = XPP_MENU_QUICK_SCREEN_ID,
    VALUE_POOL = XPP_MENU_VALUE_POOL,
    LABELS = XPP_MENU_ENTRIES + VALUE_POOL,     /* the entries' titles, then the value pool's labels */
    ALL_LABELS = LABELS + 2 * XPP_MENU_PAGES,   /* then per page: its row label and its title */
};
_Static_assert(XPP_MENU_ENTRIES <= 255 && ALL_LABELS <= 0x1000, "value pool owners are bytes; label indices are 12 bits");
_Static_assert(ENTRY_QUICK_ID + 1 == ENTRY_SETUP_ID, "entry table IDs must interleave");
_Static_assert(ENTRY_KEY <= 0xff && ENTRY_KEY >= XPP_MENU_ENTRIES - 1,
               "entry Fn/Q values must fit a byte");
_Static_assert(ENTRY_SETUP_ID + 2 * (XPP_MENU_ENTRIES - 1) < PAGE_ID,
               "menu_layout.declaration_bounds.entries: entry table IDs reach the page IDs");
/* EDIT/SAVE CUSTOM SETTING's slot page is an X-Processor 4 body's (lib/menu's XP4 provider); the other bodies carry no
 * table for it. */
#ifdef XP4_TARGET
enum { CUSTOM_SAVE_ENTRIES = XPP_MENU_ENTRIES };
_Static_assert(PAGE_ID + XPP_MENU_PAGES <= CUSTOM_SAVE_ID && CUSTOM_SAVE_ID + XPP_MENU_ENTRIES <= 0x8000,
               "custom-setting page table IDs overlap the page IDs");
#else
enum { CUSTOM_SAVE_ENTRIES = 0 };
#endif

/* Status bits, which tests assert stay zero. */
enum { STATUS_TOO_MANY = 1, STATUS_BAD_ENTRY = 2 };
volatile unsigned int xpp_menu_status;
/* Debug: MENU/OK checkpoints that accepted an open entry's value (commit_value). */
volatile unsigned int xpp_menu_commits;
/* Per entry: FUNCx_SET properties (bit k = 0x1cc + k) and Q slots (bit n =
 * QMENU 0x161 + n) assigned to it. */
volatile unsigned int xpp_menu_fn_owned[XPP_MENU_ENTRIES];
volatile unsigned int xpp_menu_q_owned[XPP_MENU_ENTRIES];
/* Debug: the last FUNCx/QMENU property and row key the assignment lists applied. */
volatile unsigned int xpp_menu_assign_last;
/* Debug: entry rows chosen with a snapshot to restore, and without. */
volatile unsigned int xpp_menu_preview_restores[2];

extern const struct xpp_menu_entry __xpp_menu_entries_start[], __xpp_menu_entries_end[];
extern const struct xpp_menu_item __x70_menu_items_start[], __x70_menu_items_end[];
extern const struct xpp_menu_setting __x70_menu_settings_start[], __x70_menu_settings_end[];
extern const char __x70mod_region_start[], __x70mod_region_end[];
/* The target's data region (equal and 0 without one): read-only declarations link there. */
extern const char __x70mod_data_region_start[], __x70mod_data_region_end[];
/* Some card layouts put writable declarations after the stock veneers. */
extern const char __xpp_extension_storage_start[] __attribute__((weak));
extern const char __xpp_extension_storage_size[] __attribute__((weak));
extern char menu_node[];
extern volatile unsigned char menu_open;
extern volatile unsigned char ui_mode;
/* lib/settings' save request; weak so a card whose entries are all XPP_MENU_ENTRY
 * declarations need not link lib/settings. An item declaration always has one. */
struct FM_NativeSettingsTicket;
extern void FM_NativeSettingsRequestSave(struct x70_settings_file *,struct FM_NativeSettingsTicket *) __attribute__((weak));
static unsigned int xpp_entries;    /* XPP_MENU_ENTRY declarations (section order) */
static unsigned int item_entries;   /* X70_MENU_ITEM declarations, by key */
static const struct xpp_menu_item *items[XPP_MENU_ENTRIES];
/* Item pages (items with .page), by key, and their rows' count (0: no row). */
static const struct xpp_menu_item *pages[XPP_MENU_PAGES];
static unsigned int page_count, page_rows_of[XPP_MENU_PAGES];
/* Flat pages: items with .page on the I.Q. page, whose list has no stock sub-list
 * screen. The page gets no row; its rows are rows of the I.Q. list in its place. */
static const struct xpp_menu_item *flats[XPP_MENU_PAGES];
static unsigned int flat_count;
static unsigned int item_counts[XPP_MENU_ENTRIES];
/* Per value list (indexed by the entry that holds its pool slots, catalog_of): its values are in its tables. Until
 * the page, list, chooser or Q slot of a row showing it is used (show_values), the list's rows have a heading's
 * tables: no value rows, an option table without rows or resources, and no option, chooser or Q resources. */
static unsigned char values_shown[XPP_MENU_ENTRIES];
static unsigned int entries;        /* both kinds; entries follow the XPP ones */
static volatile int chooser;        /* the open chooser: 1 + entry, 0 for none */
static unsigned int saved_value[XPP_MENU_ENTRIES];
static int ready, refused;
static const struct xpp_menu_item *page_opener;
#if defined(FM_XT20_STOCK_MENU) || defined(XP4_TARGET)
/* The opener of the page a Focal front end shows. The X-T20's parks stock's menu under its page;
 * the X-T3's shows the page while stock's menu shows no page (it raises stock's menu flag only
 * for the length of one apply), so there it is the context whenever stock has no page open. */
static const struct xpp_menu_item *focal_page_opener;
#endif
static unsigned int page_context;
static const struct xpp_menu_item *page_openers[XPP_MENU_PAGES];
static unsigned int page_contexts[XPP_MENU_PAGES];
static int preparing_page;
static int open_page(void);

static const struct xpp_menu_item *active_page_opener(void)
{
    int p;
#ifdef XP4_TARGET
    if (!xpp_menu_context_open(ui_mode, menu_open))
        return !focal_page_opener ? 0 : preparing_page ? page_opener : focal_page_opener;
    if (preparing_page) return page_opener;
    p = open_page();
    return p >= 0 ? page_openers[p] : focal_page_opener;
#else
    if (!xpp_menu_context_open(ui_mode, menu_open)) return 0;
    if (preparing_page) return page_opener;
#ifdef FM_XT20_STOCK_MENU
    if (focal_page_opener) return focal_page_opener;
#endif
    p = open_page();
    return p >= 0 ? page_openers[p] : 0;
#endif
}
unsigned int x70_menu_page_context(void)
{
    int p;
    const struct xpp_menu_item *opener = active_page_opener();
    if (!opener) return 0;
    if (preparing_page) return page_context;
#if defined(FM_XT20_STOCK_MENU) || defined(XP4_TARGET)
    if (opener == focal_page_opener) return focal_page_opener->context;
#endif
    p = open_page();
    return p >= 0 ? page_contexts[p] : 0;
}
const struct xpp_menu_item *x70_menu_page_opener(void) { return active_page_opener(); }

static void note_open(void);        /* defined with the open-table helpers below */
static int open_entry(void);

/* A press's answer, kept per key until that key's own release (key_route below): what its repeats and its release
 * become. ROUTE_SAME passes them on unchanged, ROUTE_CONSUME takes them, any other value is the code they go on as. */
enum { ROUTE_SAME = 0, ROUTE_CONSUME = 0xff };
struct key_route { unsigned char live, repeat, release; };
/* The press went on as `to`: its repeats are taken (one step per press), its release goes on as `to` too. */
__attribute__((unused)) static int route_to(unsigned int *code, struct key_route *route, unsigned int to)
{
    *code = to;
    route->repeat = ROUTE_CONSUME;
    route->release = (unsigned char)to;
    return 0;
}

#ifdef XPP_MENU_DYNAMIC
static void dyn_prepare(void);      /* dynamic pages (below) */
static int dyn_claims(const struct xpp_menu_item *owned);   /* an item a dynamic page serves (no entry) */
volatile unsigned int xpp_menu_dynamic_items;   /* tests: items served as dynamic page rows (prepare) */
int xpp_menu_post_key(unsigned int code);   /* post.c */
int xpp_menu_post_exit(unsigned int backs); /* post.c */
#endif

#ifdef XPP_MENU_IQ_PAGES
/* Target-header switch (off by default): real pages on the I.Q. list and pages on pages (README "Pages on
 * the I.Q. list"). Per page: its parent page (-1: it opens from a list, -2: placed nowhere), the list its
 * page tree opens from (0: none), and the layout that orders it (0: none). An entry a page layout names
 * is a row of that page (moved_to = 1 + page). Pages a layout names whose own item is not on the card
 * are synthesized here. */
static int page_parent[XPP_MENU_PAGES];
static unsigned int page_list[XPP_MENU_PAGES];
static const struct xpp_menu_layout *page_layout_of[XPP_MENU_PAGES];
static unsigned char moved_to[XPP_MENU_ENTRIES];
static struct xpp_menu_item synthetic_pages[XPP_MENU_PAGES];
static struct xpp_menu_page synthetic_titles[XPP_MENU_PAGES];
#endif

/* Extra rows in stock option lists (lib/menu-stock-choices, stock_rows.c). Weak: without
 * that library every call below is skipped and the engine behaves as before.
 * xpp_menu_stock_copy runs with the engine's own record copies (library memory only);
 * every other one is called only from a hook that has checked the menu modes. */
extern void xpp_menu_stock_copy(void) __attribute__((weak));
/* A display order for an engine list's stock rows (menu-order/xpp on the I.Q. list). Given the
 * list's firmware rows, it fills order[i], the stock row shown at position i, and answers 1.
 * Weak: without it, or when it answers 0 or no permutation, the firmware's own order. The
 * engine applies it wherever it restates the stock rows and their resources, before it places
 * the entries, so a row placed after a stock key moves with that row. Refusal restores the
 * firmware's order. */
extern int xpp_menu_stock_order(unsigned int list, const struct menu_row *stock, unsigned int count,
    unsigned char *order) __attribute__((weak));
extern void xpp_menu_stock_prepare(void) __attribute__((weak));
extern int xpp_menu_stock_apply(unsigned int *args) __attribute__((weak));
extern int xpp_menu_stock_preview(unsigned int *args) __attribute__((weak));
/* Optional native Fn catalog text and notification at the stock commit checkpoint. */
extern unsigned int xpp_menu_stock_fn_label(int picker, unsigned int key) __attribute__((weak));
extern void xpp_menu_stock_fn_committed(unsigned int slot) __attribute__((weak));
/* Optional: told the property of every setp_apply_row call before anything else (film-sims' record of its codes
 * starts its timer from it instead of polling). Must be short; it runs on the caller's task. */
extern void xpp_menu_apply_seen(unsigned int property, unsigned int key) __attribute__((weak));
/* Optional, the same call for recipes (its neutral rule: a film chosen by hand clears the recipe). Stock applies that
 * mods make through FM_ENTRY_ARGS_STOCK(setp_apply_row_hook) never reach either. */
extern void recipes_xpp_apply_seen(unsigned int property, unsigned int key) __attribute__((weak));
/* Optional, the same call for the mod that owns a stock setting's meaning (set from the Q tile or Fn
 * while its own engine runs). */
extern void xpp_menu_apply_note(unsigned int property, unsigned int key) __attribute__((weak));
/* Optional, for that owner: told of bank_snapshot (0 a chooser or popup opened, 1 DISP/BACK copies the bank back), and
 * asked first for the row key a property shows in menus (1 = answered in *key). */
extern void xpp_menu_bank_note(unsigned int restore) __attribute__((weak));
extern int xpp_menu_owner_shown(unsigned int property, unsigned int *key) __attribute__((weak));
extern int xpp_menu_stock_shown(unsigned int property, unsigned int *key, unsigned int caller) __attribute__((weak));
extern int xpp_menu_stock_effective_key(unsigned int property, unsigned int *key) __attribute__((weak));
extern void xpp_menu_stock_like(unsigned int property, unsigned int *key) __attribute__((weak));
extern void xpp_menu_stock_checkpoint(unsigned int restore) __attribute__((weak));
/* Re-reads the open stock list's rows, enabled rows, cursor and scroll after the engine
 * changed its table in place (xp4/list_resync.c). Without it a list closes as stock does. */
extern void xpp_menu_stock_resync(void) __attribute__((weak));
extern unsigned int xpp_menu_stock_q_icon(unsigned int word) __attribute__((weak));
extern unsigned int xpp_menu_stock_rec_icon(unsigned int word,
                                           unsigned int width, unsigned int height) __attribute__((weak));
/* Optional, the same checkpoint for recipes (its Q/Fn RECIPES preview: 0 keeps it, 1 is DISP/BACK's restore). */
extern void recipes_xpp_checkpoint(unsigned int restore) __attribute__((weak));
#ifdef XPP_MENU_DRAW_LABEL
/* Optional (film-sims' LEICA X rows): the text to draw for a stock value object whose resource word is `word`, or 0 for
 * stock's own; *dim = 1 draws it dimmed. xpp_menu_stock_refuse(property) nonzero: the stock popup's apply of that setting
 * is refused (nothing is written). Both short, stateless, called from the draw / apply hooks only. */
extern const char *xpp_menu_stock_value_text(unsigned int word, int *dim) __attribute__((weak));
extern int xpp_menu_stock_refuse(unsigned int property) __attribute__((weak));
/* Optional: a declared XPP_MENU_TEXT's text just before it is drawn; returns the text to draw (may be ""); *dim = 1 dims it. */
extern const char *xpp_menu_declared_text(const char *text, int *dim) __attribute__((weak));
#endif

extern volatile unsigned char ui_mode;

/* The menus, the Fn chooser and the Q screen exist only in REC, PLAY and the
 * set-up modes. Stock also enters several of the hooked functions in the
 * updater and JIG, so the settings and menu-request hooks test this first and
 * return before any write: stock runs and returns its own result there. Not
 * tested: menu_table_by_key (the boot-time table walk needs it), the Fn hooks
 * (a Fn press only) and osd_line_object_draw (no write for an undeclared word). */
static int menu_mode(void)
{
    return !refused && xpp_menu_mode_allowed(ui_mode);
}

int x70_menu_rec_without_active_menu(void)
{
    return ui_mode == MODE_REC && menu_open == 0;
}

/* Past every stock item key. Stock's row walks end a list only at the whole row {ROW_END, 0}: a terminator
 * written over a row that still holds a child is counted as one more row (a ghost row whose OK opens that
 * child). Rows are rebuilt with fewer entries when an item hides or a catalog shrinks, so every terminator
 * lib/menu writes is the whole row. */
enum { ROW_END = XPP_MENU_ROW_END };
#define ROWS_OFFSET __builtin_offsetof(struct menu_table, rows)
#define RESOURCES_OFFSET __builtin_offsetof(struct menu_table, resources)

/* Tables that grow with XPP_MENU_ENTRIES and that only prepare() and later code fill: on X-Processor 4 they join
 * the late-start buffers, as the resource records do. */
#ifdef XP4_TARGET
#define XPP_MENU_TABLES_LATE(name) X70_DATA_REGION_LATE(name)
#else
#define XPP_MENU_TABLES_LATE(name)
#endif
/* Per entry: the Fn chooser (stock FUNCTION_PXL_TBL: its menu index, kind and flags, rows a
 * page and ID), the Q popup (QUICKMENU_PIXEL_TBL, parent QUICK_SELECTABLE_TBL) and the SET-UP
 * option table (a stock list's popup, SETUP_FRAME_NO_MEM_TBL for SAVE DATA SET-UP, parent the
 * list). All three share the value rows. The headers' stock values (X-T20: chooser menu index
 * 0x208, 0xb rows a page, ID 8; Q popup 258, 5 rows; option 0x34b, 8 rows) are read from the
 * firmware image by lib/menu/xpp-layout. */
struct menu_table xpp_menu_choosers[XPP_MENU_ENTRIES] XPP_MENU_TABLES_LATE(menu_choosers);
struct menu_table xpp_menu_quick[XPP_MENU_ENTRIES] XPP_MENU_TABLES_LATE(menu_quick);
struct menu_table xpp_menu_setup_options[XPP_MENU_ENTRIES] XPP_MENU_TABLES_LATE(menu_setup_options);
/* The same option table for an entry's row on EDIT/SAVE CUSTOM SETTING's slot page (its own header: that page is
 * the parent), sharing the value rows and records. */
struct menu_table xpp_menu_custom_save_options[CUSTOM_SAVE_ENTRIES] XPP_MENU_TABLES_LATE(menu_custom_save_options);
/* One list-only caption override per value list (indexed by catalog_of). Restore it before popup drawing
 * without rebuilding a dynamic catalog or calling its label providers. */
#ifndef FM_MENU_OPTION_CAPTION_WORD
#define FM_MENU_OPTION_CAPTION_WORD 2
#endif
static unsigned int caption_resource[XPP_MENU_ENTRIES], caption_row[XPP_MENU_ENTRIES];
static unsigned char caption_active[XPP_MENU_ENTRIES];
/* Entry e's values are pool slots value_base[e] .. + count_of(e) - 1. Items that show one value list (an item and
 * the items whose .choice_values names it, values_list) hold one set of slots, sized for the largest of them:
 * catalog_of[e] is the entry that took them (e itself for a list of its own), and the rows start at
 * value_base[e] + catalog_of[e] (each list ends with a ROW_END row). Stock only reads the rows, the two resource
 * records and the label (lib.json's xpp.audit.stock_reads); what differs per row is lib/menu's own writing into
 * them: the Q records' word 0 (the row's title), its choice_resource_fn words and labels, the list
 * caption override and the row count. So the slots hold one row's rendering at a time: values_holder[c] is
 * 1 + the entry whose values fill list c's slots, 0 for a mix; a row's popup, chooser or Q table is rendered
 * again before it opens when another row holds them (note_open, show_values), and a row's shown value is
 * rendered into its slot when stock asks for it (hold_value). value_entry: the entry whose rendering a slot holds.
 * xpp_menu_values_used: slots taken. */
static unsigned short value_base[XPP_MENU_ENTRIES];
static unsigned char catalog_of[XPP_MENU_ENTRIES], values_holder[XPP_MENU_ENTRIES];
static unsigned char value_entry[VALUE_POOL];
volatile unsigned int xpp_menu_values_used;
struct menu_row xpp_menu_value_rows[VALUE_POOL + XPP_MENU_ENTRIES] XPP_MENU_TABLES_LATE(menu_value_rows);
/* The open Fn chooser's values, from row 0. Stock shows one chooser at a time, and menu_table_by_key returns a
 * chooser table only for `chooser`, so every xpp_menu_choosers table shares these records: chooser_records() writes
 * them before `chooser` changes to an entry, and refresh_entry again for that entry. */
static struct menu_resource chooser_resources[XPP_MENU_VALUES] X70_DATA_REGION_LATE(menu_chooser_resources);
static struct menu_resource setup_option_resources[VALUE_POOL] X70_DATA_REGION_LATE(menu_setup_option_resources);
/* The Q tile draws the current row's word 4: an icon ID (0xff......) becomes
 * a type-0x10 object through osd_line_object_draw, any other word is read as
 * a string pointer (0x2663a8c). An entry's quick_icons are drawn by stock code;
 * without them the values use ICON_TAG IDs, which the label hook turns into
 * text like the TAG words. */
static struct menu_resource quick_resources_of[VALUE_POOL] X70_DATA_REGION_LATE(menu_quick_resources_of);
static char labels[ALL_LABELS][XPP_MENU_LABEL] X70_DATA_REGION_LATE(menu_labels);
/* Stock code reads both arrays when an entry's rows are drawn or chosen: the label text through the
 * stock text encoder and length scan, the option records through menu_value_resource. These aliases
 * give the audit exact extents to name (lib.json's xpp.audit.stock_reads); the arrays and their
 * code stay as they are. */
extern struct menu_resource xpp_menu_setup_option_resources[XPP_MENU_ENTRIES][XPP_MENU_VALUES]
    __attribute__((alias("setup_option_resources")));
extern char xpp_menu_labels[ALL_LABELS][XPP_MENU_LABEL] __attribute__((alias("labels")));

static unsigned int title_label(unsigned int e) { return e; }
static unsigned int value_slot(unsigned int e, unsigned int v) { return value_base[e] + v; }
static unsigned int value_label(unsigned int e, unsigned int v) { return XPP_MENU_ENTRIES + value_slot(e, v); }
static struct menu_row *value_rows_of(unsigned int e) { return &xpp_menu_value_rows[value_base[e] + catalog_of[e]]; }
/* e wrote part of its value list's slots: slots another row held are a mix now. */
static void release_values(unsigned int e)
{
    if (values_holder[catalog_of[e]] != e + 1) values_holder[catalog_of[e]] = 0;
}
static unsigned int page_label(unsigned int p) { return LABELS + 2 * p; }
static unsigned int page_title_label(unsigned int p) { return LABELS + 2 * p + 1; }
static unsigned int entry_property(unsigned int e) { return ENTRY_PROPERTY + 2 * e; }
static unsigned char entry_assigned_key[XPP_MENU_ENTRIES];
static unsigned int entry_key(unsigned int e) { return e < entries ? entry_assigned_key[e] : 0; }
static unsigned int entry_item(unsigned int e) { return ENTRY_ITEM + e; }
static const struct xpp_menu_entry *entry(unsigned int e) { return &__xpp_menu_entries_start[e]; }

/* An X70_MENU_ITEM declaration's choice record, as lib/settings' struct
 * x70_setting_choice lays it out (name, value, description since d99227b021). The engine
 * does not link lib/settings, so it reads the declaration's own array through this copy;
 * may_alias makes that read defined. The copy must keep the record's size: with the old
 * 8-byte copy every static choice list stopped after its first choice (the second
 * record's name was read from the first one's description). */
struct xpp_menu_choice { const char *name; int value; const char *description; } __attribute__((may_alias));
_Static_assert(sizeof(struct xpp_menu_choice) == 3 * sizeof(void *),
               "xpp_menu_choice must match lib/settings' struct x70_setting_choice");

/* Host-only walkthrough inspection ABI (decomp/tools/mod_menu_manifest_xpp.py, an unloaded section):
 * the X70_MENU_ITEM record and choice layouts, then where prepare() leaves its row order for
 * emulator/viewer/xpp/mod_menu.py: an item's list row key is ENTRY_ITEM + e (e = xpp_entries + its
 * index in items[]), a page's PAGE_ITEM + p. No guest storage or execution. */
const unsigned int xpp_menu_walkthrough_contract[]
__attribute__((used, aligned(4), section(".xpp.menu_walkthrough_layout"))) = {
    0x4d575058u, 2, sizeof(struct xpp_menu_item),
    __builtin_offsetof(struct xpp_menu_item, parent),
    __builtin_offsetof(struct xpp_menu_item, parent_item),
    __builtin_offsetof(struct xpp_menu_item, label),
    __builtin_offsetof(struct xpp_menu_item, key),
    __builtin_offsetof(struct xpp_menu_item, page),
    __builtin_offsetof(struct xpp_menu_item, open_page),
    __builtin_offsetof(struct xpp_menu_item, activate),
    __builtin_offsetof(struct xpp_menu_item, fn_action),
    __builtin_offsetof(struct xpp_menu_item, choices),
    __builtin_offsetof(struct xpp_menu_item, choice_labels),
    __builtin_offsetof(struct xpp_menu_item, dynamic_choices),
    __builtin_offsetof(struct xpp_menu_item, choice_capacity),
    sizeof(struct xpp_menu_choice),
    __builtin_offsetof(struct xpp_menu_choice, value),
    __builtin_offsetof(struct xpp_menu_list, list),
    (unsigned int)items, (unsigned int)&xpp_entries, (unsigned int)&entries,
    (unsigned int)pages, (unsigned int)&page_count, ENTRY_ITEM, PAGE_ITEM,
};

static int is_item(unsigned int e) { return e >= xpp_entries; }
/* A linked provider owns publication; the legacy entry still reserves its
 * original index and values so callbacks and recount retain their identities. */
static int entry_published(unsigned int e)
{
    return is_item(e) || !entry(e)->hidden_by_provider;
}
static const struct xpp_menu_item *item(unsigned int e) { return items[e - xpp_entries]; }
static int page_index(const struct xpp_menu_item *page)
{
    unsigned int p;
    for (p = 0; p < page_count; ++p)
        if (pages[p] == page) return (int)p;
    return -1;
}
/* Whether a page whose .parent is `list` is flat (README "Pages"): a page on the I.Q. list is,
 * unless the target builds real pages there, with stock's REC navigation (XPP_MENU_IQ_PAGES) or
 * as page tables only (XPP_MENU_IQ_PAGE_TABLES). */
static int flat_list(unsigned int list)
{
#ifdef XPP_MENU_IQ_PAGE_TABLES
    (void)list;
    return 0;
#else
    return list == XPP_MENU_SETUP_IMAGE;
#endif
}
/* The flat page an item is a row of, or 0. */
static const struct xpp_menu_item *flat_of(const struct xpp_menu_item *owned)
{
    unsigned int f;
    for (f = 0; owned->parent_item && f < flat_count; ++f)
        if (flats[f] == owned->parent_item) return flats[f];
    return 0;
}
/* Key order: a flat page's rows take the page's key, then their own. */
static int key_of(const struct xpp_menu_item *owned)
{
#ifdef XPP_MENU_NESTED_FLAT
    /* A flat page on a flat page (XPP_MENU_NESTED_FLAT): its rows take the outer page's key. */
    return flat_of(owned) ? key_of(flat_of(owned)) : owned->key;
#else
    return flat_of(owned) ? flat_of(owned)->key : owned->key;
#endif
}
static int key_after(const struct xpp_menu_item *first, const struct xpp_menu_item *second)
{
    if (key_of(first) != key_of(second)) return key_of(first) > key_of(second);
    if (flat_of(first) && flat_of(second) && first->key != second->key)
        return first->key > second->key;
    /* A caption may share its first control's key without renumbering controls. */
    if (first->parent == second->parent && first->parent_item == second->parent_item &&
        first->heading != second->heading) return !first->heading;
    return 0;
}
/* The page an entry is a row of, or -1. */
static int page_of(unsigned int e)
{
#ifdef XPP_MENU_IQ_PAGES
    if (moved_to[e]) return moved_to[e] - 1;
#endif
    if (!is_item(e)) return entry(e)->parent_item ? page_index(entry(e)->parent_item) : -1;
    return item(e)->parent_item ? page_index(item(e)->parent_item) : -1;
}
static const struct xpp_menu_choice *choice(const struct xpp_menu_item *owned, unsigned int index)
{
    return &((const struct xpp_menu_choice *)owned->choices)[index];
}

static int feature_visible(const struct xpp_menu_item *owned)
{
    const struct xpp_menu_setting *record;
    for (record = __x70_menu_settings_start; record < __x70_menu_settings_end; ++record)
        if (record->item == owned)
            return !xpp_menu_feature_hidden(record->feature);
    return 1;
}

static int item_visible(const struct xpp_menu_item *owned)
{
    return feature_visible(owned) && (!owned->visible || owned->visible(owned));
}

/* Counts are checked rather than truncated. A declaration may reserve a larger
 * vocabulary than its live catalog, but every live count must fit both bounds. */
static unsigned int choices_count(const struct xpp_menu_item *owned)
{
    unsigned int n = 0;
    const struct xpp_menu_choices *catalog = owned->dynamic_choices;
    if (catalog) {
        if (owned->choices || owned->value || !catalog->count || !catalog->label || !catalog->apply) return 0;
        if (!!catalog->checkpoint != !!catalog->restore) {
            xpp_menu_status |= STATUS_BAD_ENTRY;
            return 0;
        }
        n = catalog->count(owned);
        if (!owned->choice_capacity || n > owned->choice_capacity || n > XPP_MENU_VALUES) {
            xpp_menu_status |= STATUS_TOO_MANY;
            return 0;
        }
        return n;
    }
    if (!owned->choices || !owned->choice_labels) return 0;
    while (n < XPP_MENU_VALUES && choice(owned, n)->name) ++n;
    if (n == XPP_MENU_VALUES && choice(owned, n)->name) {
        xpp_menu_status |= STATUS_TOO_MANY;
        return 0;
    }
    return n;
}

/* A row computed while the camera runs is a value or not as its catalog says. */
static int opens_choices(const struct xpp_menu_item *owned)
{
    return owned->dynamic_choices && owned->dynamic_choices->opens && owned->dynamic_choices->opens(owned);
}

/* An item with .activate and no values: its row acts, it has nothing to choose. */
static int action_row(const struct xpp_menu_item *owned)
{
    if (!owned->activate || owned->value || owned->choices) return 0;
    return !owned->dynamic_choices || (owned->dynamic_choices->opens && !opens_choices(owned));
}

/* MENU/OK on the item's row is its .activate's to answer. */
static int row_activates(const struct xpp_menu_item *owned)
{
    return owned->activate && !opens_choices(owned);
}

static int fn_action_item(const struct xpp_menu_item *owned)
{
    return owned->fn_action && !owned->page && !owned->value &&
        !owned->choices && !owned->dynamic_choices;
}

#ifdef XPP_MENU_FN_ACTION
/* An Fn-only row (xpp_menu_entries.h, XPP_MENU_FN_ACTION): fn_action, no values, on no list or page. */
static int fn_only(const struct xpp_menu_item *owned)
{
    return owned->fn_action && !owned->value && !owned->choices && !owned->dynamic_choices &&
           !owned->parent && !owned->parent_item && !owned->page && !owned->activate;
}
#define FN_ONLY(e) (is_item(e) && fn_only(item(e)))
#else
#define FN_ONLY(e) 0
#endif

#ifdef XPP_MENU_RELABEL
/* An XPP_MENU_ENTRY's value count after xpp_menu_entry_recount (n + 1; 0: the declared count). */
static unsigned char entry_shown[XPP_MENU_ENTRIES];
#endif
static int entry_hidden(unsigned int e)
{
    return e < xpp_entries && xpp_menu_entry_hidden(entry(e));
}

static unsigned int count_of(unsigned int e)
{
#ifdef XPP_MENU_RELABEL
    if (!is_item(e) && entry_shown[e]) return entry_shown[e] - 1u;
#endif
    return is_item(e) ? item_counts[e - xpp_entries] : entry(e)->count;
}
/* The value list an item shows: the declaration its .choice_values names, else its own; 0 for an
 * XPP_MENU_ENTRY or an item without choices. Rows showing one list share its pool slots (prepare). */
static const struct xpp_menu_item *values_list(unsigned int e)
{
    const struct xpp_menu_item *owned;
    if (!is_item(e)) return 0;
    owned = item(e);
    if (!owned->choices && !owned->dynamic_choices) return 0;
    return owned->choice_values ? owned->choice_values : owned;
}
/* Pool slots entry e needs: its declared count, or an XPP_MENU_ENTRY's larger .capacity (recount). */
static unsigned int reserve_of(unsigned int e)
{
    unsigned int capacity;
    if (is_item(e)) {
        const struct xpp_menu_item *owned = item(e);
        if (owned->dynamic_choices) return owned->choice_capacity > XPP_MENU_VALUES ? XPP_MENU_VALUES : owned->choice_capacity;
        if (owned->value_resource_fn && !item_counts[e - xpp_entries]) return 1;
        return item_counts[e - xpp_entries];
    }
    capacity = entry(e)->capacity > XPP_MENU_VALUES ? XPP_MENU_VALUES : entry(e)->capacity;
    return capacity > entry(e)->count ? capacity : entry(e)->count;
}

/* An item's current value as a choice index among its first count choices (an entry's, or a dynamic page row's). */
static unsigned int item_get(const struct xpp_menu_item *owned, unsigned int count)
{
    unsigned int v;
    if (owned->dynamic_choices) {
        int current = owned->dynamic_choices->current ? owned->dynamic_choices->current(owned) : -1;
        return current >= 0 && (unsigned int)current < count ? (unsigned int)current : 0;
    }
    for (v = 0; v < count; ++v)
        if (choice(owned, v)->value == *owned->value) return v;
    return 0;
}
/* An entry's current value as a choice index. */
static unsigned int get_of(unsigned int e)
{
    if (!is_item(e)) return entry(e)->get();
    return item_get(item(e), count_of(e));
}

static void item_set(const struct xpp_menu_item *owned, unsigned int count, unsigned int v);
/* Apply a choice index: an XPP entry through its own set, an item by storing the
 * choice's value and asking lib/settings to save its section when it changed. */
static void set_of(unsigned int e, unsigned int v)
{
    if (!is_item(e)) { entry(e)->set(v); return; }
    item_set(item(e), count_of(e), v);
}
/* An item's choice v (< count): a catalog's allowed/apply, else the choice's value stored, .changed and the save request. */
static void item_set(const struct xpp_menu_item *owned, unsigned int count, unsigned int v)
{
    int value;
    if (v >= count) return;
    if (owned->dynamic_choices) {
        const struct xpp_menu_choices *catalog = owned->dynamic_choices;
        if (catalog->allowed && !catalog->allowed(owned, v)) return;
        if (catalog->current && catalog->current(owned) == (int)v) return;
        catalog->apply(owned, v);
        return;
    }
    value = choice(owned, v)->value;
    if (*owned->value == value) return;
    *owned->value = value;
    if (owned->changed) owned->changed(value);
    if (owned->file && FM_NativeSettingsRequestSave) FM_NativeSettingsRequestSave(owned->file, 0);
}

/* The list (XPP_MENU_SETUP_*) an entry asks a row in, 0 for none; an item's is its
 * parent's (0 for a page row). prepare() refuses a list without a binding (1 ..
 * XPP_MENU_LAYOUT_LISTS with the layout, else 1 .. XPP_MENU_SETUP_LISTS). */
static unsigned int setup_of(unsigned int e)
{
    if (!entry_published(e)) return 0;
#ifdef XPP_MENU_IQ_PAGES
    if (page_of(e) >= 0) return 0;      /* a page row (also an entry or item a page layout moved) */
#endif
    if (!is_item(e)) return entry(e)->parent_item ? 0 : entry(e)->setup_list;
#ifdef XPP_MENU_NESTED_FLAT
    {
        /* A row of a flat page on a flat page (lib/shape-state's SHAPE & ASPECT on FUJIMOD): the
         * inner page has no .parent list, so the list is the outer page's. Reading the inner
         * page's null .parent read RAM 0 (stage 2 on the camera) as the list. */
        const struct xpp_menu_item *flat = flat_of(item(e));
        while (flat && !flat->parent) flat = flat_of(flat);
        if (flat) return flat->parent->list;
    }
#else
    if (flat_of(item(e))) return flat_of(item(e))->parent->list;
#endif
    return item(e)->parent ? item(e)->parent->list : 0;
}

/* The stock slot page (lib/menu's XP4 provider), or 0 on a card without it; an entry's row on it follows the stock row
 * custom_save_after_key names. */
extern const struct xpp_menu_stock_list xpp_menu_custom_save_list __attribute__((weak));
static const struct xpp_menu_stock_list *custom_save_list(void)
{
#ifdef XP4_TARGET
    return &xpp_menu_custom_save_list;
#else
    return 0;
#endif
}
static unsigned int custom_save_after_key_of(unsigned int e)
{
    return !is_item(e) && custom_save_list() ? entry(e)->custom_save_after_key : 0;
}

/* Control configuration rows and context-dependent standalone-page children are
 * menu configuration, not additional Fn/Q actions. Other existing rows retain
 * their original enrollment behavior. */
static int assignable_entry(unsigned int e, unsigned int exclusion)
{
    if (!entry_published(e) || !count_of(e) || setup_of(e) == XPP_MENU_SETUP_BUTTONS) return 0;
    if (is_item(e)) {
        const struct xpp_menu_item *owned = item(e);
#ifdef XPP_MENU_DYNAMIC
        if (owned->menu_only) return 0;       /* a page opener: no Fn or Q row */
#endif
        if (owned->assignment_exclusions & exclusion) return 0;
#if defined(XPP_STOCK_SECTION_LISTS) && defined(XPP_MENU_LAYOUT)
        unsigned int depth = 0;
        while (owned->parent_item && depth++ < 4) owned = owned->parent_item;
        if (!owned->parent || owned->parent->list == XPP_MENU_SETUP_BUTTONS) return 0;
#else
#ifdef FM_BUTTONS_TAKE_WORDED_SETTINGS
        /* A row of a page on a page (FILM EFFECTS > HALATION): the outermost page has the list. */
        while (owned->parent_item && owned->parent_item->parent_item) owned = owned->parent_item;
#endif
        if (owned->parent_item && !owned->parent_item->parent) return 0;
#endif
        /* Last: it can describe the item's whole menu node, and stock asks this while it draws a menu. */
        if (!item_visible(item(e))) return 0;
    } else if (entry(e)->assignment_exclusions & exclusion) return 0;
    return 1;
}

static int fn_assignable_entry(unsigned int e)
{
    if (is_item(e)) {
        if (item(e)->assignment_exclusions & XPP_MENU_EXCLUDE_FN) return 0;
        if (fn_action_item(item(e))) return item_visible(item(e));
    }
    return assignable_entry(e, XPP_MENU_EXCLUDE_FN);
}

static void copy_label(char *out, const char *text)
{
    unsigned int n;
    if (!text) text = "";                   /* a catalog label() may return none */
    for (n = 0; n < XPP_MENU_LABEL - 1 && text[n]; ++n) out[n] = text[n];
    out[n] = 0;
}

/* A row title longer than a label holds (HIDE FILMS' "Nostalgic Neg. (approx.)", the FILM SIMULATION picker's own
 * names): the row shows this text, in full, instead of the 15-character copy; stock fits it to the label box as it
 * does its own long rows (EDIT/SAVE CUSTOM SETTING). 0 for a title that fits. The text is the declaration's (an
 * item's label or label_text result, a constant string), read again on every draw. Indexed by entry; the label
 * copy stays for the Fn and Q lists and for tests (xpp_menu_long_title_stride: entry e's title is label e * stride;
 * titles are labels 0 .. XPP_MENU_ENTRIES - 1, so 1). */
const char *xpp_menu_long_titles[XPP_MENU_ENTRIES];
const volatile unsigned int xpp_menu_long_title_stride = 1;   /* read by the hook, so it is linked */
#ifdef XPP_MENU_LABEL_TEXT
static void copy_title(unsigned int e, const char *text)
{
    unsigned int n = 0;
    copy_label(labels[title_label(e)], text);
    if (text) while (text[n] && n < XPP_MENU_LABEL) ++n;
    xpp_menu_long_titles[e] = n >= XPP_MENU_LABEL ? text : 0;
}
#endif

static int entry_by_property(unsigned int property)
{
    unsigned int offset = property - ENTRY_PROPERTY;
    return !(offset & 1) && offset / 2 < entries ? (int)(offset / 2) : -1;
}

static int entry_by_key(unsigned int key)
{
    unsigned int e;
    if (!key) return -1;
    for (e = 0; e < entries; ++e)
        if (entry_assigned_key[e] == key) return (int)e;
    return -1;
}

#ifdef XPP_MENU_RELABEL
/* A front end that caches row text (Focalized UI's per-tab rows) redraws from the new labels: weak, defined by the
 * body's front end, called on the ui task. */
extern void xpp_menu_labels_changed(void) __attribute__((weak));
/* Target-header switch (off by default): a catalog item's value labels again from its
 * label() (the engine copies them once, at the first menu-table lookup, before the card is
 * read). The count stays the one built then. 0 relabelled, -1 not an item of this card. */
static void prepare(void);
int xpp_menu_relabel(const struct xpp_menu_item *owned)
{
    unsigned int e, v;
    prepare();
    for (e = xpp_entries; e < entries; ++e) {
        if (item(e) != owned) continue;
        if (!owned->dynamic_choices || !owned->dynamic_choices->label) return -1;
        for (v = 0; v < count_of(e); ++v)
            copy_label(labels[value_label(e, v)], owned->dynamic_choices->label(owned, v));
        release_values(e);
        if (xpp_menu_labels_changed) xpp_menu_labels_changed();
        return 0;
    }
    return -1;
}

static int open_entry(void);
/* An XPP_MENU_ENTRY's values again: count values 1 .. XPP_MENU_VALUES, labels from its format/values and Q icons
 * from its quick_icons (0: the value text), on the `ui` task while none of its tables is open (aspect-ratio's
 * catalog after EDIT ASPECT RATIOS or a card load). 0 done, -1 not an entry of this card, -16 its table is open. */
int xpp_menu_entry_recount(const struct xpp_menu_entry *owned, unsigned int count)
{
    unsigned int e, v;
    prepare();
    if (!count || count > XPP_MENU_VALUES) return -22;
    for (e = 0; e < xpp_entries; ++e) {
        if (entry(e) != owned) continue;
        if (count > reserve_of(e)) return -22;      /* the pool slots prepare kept for it */
        if (open_entry() == (int)e) return -16;
        for (v = 0; v < count; ++v) {
            if (owned->values) copy_label(labels[value_label(e, v)], owned->values[v]);
            else {
                owned->format(v, labels[value_label(e, v)]);
                labels[value_label(e, v)][XPP_MENU_LABEL - 1] = 0;
            }
            value_rows_of(e)[v].key = v;
            setup_option_resources[value_slot(e, v)] = (struct menu_resource){{
                !is_item(e) && entry(e)->popup_kind ? TAG | title_label(e) : 0,
                TAG | value_label(e, v), TAG | value_label(e, v), 0,
                /* word 4: the drum column's small labels (stock's drums give icons there, 0xff000773..; a text id draws too) */
                !is_item(e) && entry(e)->popup_kind ? TAG | value_label(e, v) : 0, 0 }};
            quick_resources_of[value_slot(e, v)] = (struct menu_resource){{
                TAG | title_label(e), 0, TAG | value_label(e, v), 0,
                owned->quick_icons && owned->quick_icons[v] ? owned->quick_icons[v] : ICON_TAG | value_label(e, v), 0 }};
        }
        value_rows_of(e)[count] = (struct menu_row){ROW_END, 0};
        xpp_menu_quick[e].rows_per_page = XPP_MENU_QUICK_COUNT(count);
        entry_shown[e] = (unsigned char)(count + 1);
        return 0;
    }
    return -1;
}
#endif

const struct xpp_menu_entry *xpp_menu_chooser_entry(void)
{
    unsigned int e = chooser ? (unsigned int)chooser - 1 : 0;
    return chooser && !is_item(e) ? entry(e) : 0;
}

const struct xpp_menu_item *xpp_menu_chooser_item(void)
{
    unsigned int e = chooser ? (unsigned int)chooser - 1 : 0;
    return chooser && is_item(e) ? item(e) : 0;
}

/* SETUP_FUNC_SET_TBL (ID 0x1cd) is the child of every row of the Fn button
 * list (0xe823a4, rows {Fn index, 0xeafab0}), so the menu enters it by
 * pointer and never asks menu_table_by_key for it. Its header is read-only at
 * run time (xpro-lab menu-system.md), so card words repoint its rows (+0x10)
 * and resources (+0x14) at copies with the entries appended, as the X70 mod
 * repoints the IMAGE SIZE picker. The rows are static with the stock rows
 * only: the boot table walk (0xb51d40) reads the first row's item in every
 * mode, before any hook runs. The entries' rows and all resources are added at
 * the first menu hook call (seg5 is loaded by then); nothing reads past the
 * stock rows earlier. The Q value list (RECMENU_QMENU_SELECT1_TBL) and the Q
 * screen's item table (QUICK_SELECTABLE_TBL) are extended the same way. */
/* X-Processor 4: the stock rows are not restated, so the build carries no firmware bytes. The boot
 * walk (menu_table_boot_walk) looks each table up through menu_table_by_key before it reads the
 * table's first row; that lookup's hook prepares the menu, and prepare() first copies each list's
 * stock rows from the firmware's own table (fill_stock_rows). Until then a list is empty. */
#ifdef XP4_TARGET
#define STOCK_ROWS(list) {ROW_END, 0}
#else
#define STOCK_ROWS(list) list, {ROW_END, 0}
#endif
#define FUNC_STOCK_ROWS XPP_STOCK_FUNC_ROWS
#define QUICK_STOCK_ROWS XPP_STOCK_QUICK_ROWS
#define SELECTABLE_STOCK_ROWS XPP_STOCK_SELECTABLE_ROWS
#define FUNC_SLOTS 8
extern char setup_func_set_table[], quick_menu_item_table[], quick_selectable_table[];
extern const struct menu_row setup_func_set_rows[], quick_menu_item_rows[], quick_selectable_rows[];
extern const struct menu_resource setup_func_set_resources[], quick_menu_item_resources[], quick_selectable_resources[];

/* Global, not static: the boot-time menu-table walk (stock menu_table_boot_walk) reads the first
 * row of each replaced table, so a mod linking this library names these arrays in its audit
 * stock_reads. */

struct menu_row xpp_menu_entries_func_rows[FUNC_STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    STOCK_ROWS(XPP_STOCK_FUNC_ROW_LIST),
};
static struct menu_resource func_resources[FUNC_STOCK_ROWS + XPP_MENU_ENTRIES] X70_DATA_REGION_LATE(menu_func_resources);
/* One-based entry index per displayed mod Fn row; stock rows are zero. */
static unsigned int fn_entry_by_row[FUNC_STOCK_ROWS + XPP_MENU_ENTRIES];
/* One-based stock resource index per displayed stock Fn row; mod rows are zero. */
static unsigned int fn_stock_row_by_row[FUNC_STOCK_ROWS + XPP_MENU_ENTRIES];
/* Settings may decode before the first native menu lookup prepares the rows. */
static const struct xpp_menu_item *pending_fn_item[FUNC_SLOTS];
static unsigned int pending_fn_mask;
static unsigned int fn_commit_slot;     /* one-based; zero if no Fn choice was accepted */
FM_HOOK_WORD((unsigned int)setup_func_set_table + ROWS_OFFSET, xpp_menu_entries_func_rows, setup_func_set_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_func_set_table + RESOURCES_OFFSET, func_resources, setup_func_set_resources, FM_PHASE_STARTUP);

static int insert_fn_row(unsigned int e, unsigned int *count)
{
    unsigned int insert = FUNC_STOCK_ROWS + *count, encoded, anchor, i, j, mapped;
    if (is_item(e) && (encoded = item(e)->fn_after_key)) {
        anchor = encoded - 1;
        for (i = 0; i < FUNC_STOCK_ROWS; ++i)
            if (setup_func_set_rows[i].key == anchor) break;
        if (i == FUNC_STOCK_ROWS) return -22;
        for (i = 0; i < FUNC_STOCK_ROWS + *count; ++i)
            if (fn_stock_row_by_row[i] && xpp_menu_entries_func_rows[i].key == anchor) break;
        if (i == FUNC_STOCK_ROWS + *count) return -22;
        insert = i + 1;
        while (insert < FUNC_STOCK_ROWS + *count) {
            mapped = fn_entry_by_row[insert];
            if (!mapped || !is_item(mapped - 1) || item(mapped - 1)->fn_after_key != encoded) break;
            ++insert;
        }
    }
    for (j = FUNC_STOCK_ROWS + *count; j > insert; --j) {
        xpp_menu_entries_func_rows[j] = xpp_menu_entries_func_rows[j - 1];
        fn_entry_by_row[j] = fn_entry_by_row[j - 1];
        fn_stock_row_by_row[j] = fn_stock_row_by_row[j - 1];
    }
    xpp_menu_entries_func_rows[insert] = (struct menu_row){entry_key(e), 0};
    fn_entry_by_row[insert] = e + 1;
    fn_stock_row_by_row[insert] = 0;
    ++*count;
    return 0;
}

static int fn_owner_set_ready(unsigned int slot, const struct xpp_menu_item *wanted)
{
    unsigned int e, bit;
    if (slot >= FUNC_SLOTS) return -22;
    bit = 1u << slot;
    for (e = 0; e < XPP_MENU_ENTRIES; ++e) xpp_menu_fn_owned[e] &= ~bit;
    if (!wanted) return 0;
    for (e = xpp_entries; e < entries; ++e) {
        if (item(e) == wanted && fn_assignable_entry(e)) {
            xpp_menu_fn_owned[e] |= bit;
            return 0;
        }
    }
    return -22;
}

static int declared_item_pointer(const struct xpp_menu_item *wanted)
{
    const struct xpp_menu_item *declared;
    for (declared = __x70_menu_items_start; declared < __x70_menu_items_end; ++declared)
        if (declared == wanted) return 1;
    return 0;
}

int xpp_menu_fn_assignment_restore(unsigned int slot, const struct xpp_menu_item *wanted)
{
    if (slot >= FUNC_SLOTS || (wanted && !declared_item_pointer(wanted))) return -22;
    if (!ready) {
        pending_fn_item[slot] = wanted;
        pending_fn_mask |= 1u << slot;
        return 0;
    }
    return fn_owner_set_ready(slot, wanted);
}

static void restore_pending_fn_assignments(void)
{
    unsigned int slot;
    for (slot = 0; slot < FUNC_SLOTS; ++slot)
        if (pending_fn_mask & (1u << slot) && fn_owner_set_ready(slot, pending_fn_item[slot]))
            xpp_menu_status |= STATUS_BAD_ENTRY;
    pending_fn_mask = 0;
}

struct menu_row xpp_menu_entries_quick_rows[QUICK_STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    STOCK_ROWS(XPP_STOCK_QUICK_ROW_LIST),
};
static struct menu_resource quick_resources[QUICK_STOCK_ROWS + XPP_MENU_ENTRIES] X70_DATA_REGION_LATE(menu_quick_resources);
FM_HOOK_WORD((unsigned int)quick_menu_item_table + ROWS_OFFSET, xpp_menu_entries_quick_rows, quick_menu_item_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quick_menu_item_table + RESOURCES_OFFSET, quick_resources, quick_menu_item_resources, FM_PHASE_STARTUP);

/* QUICK_SELECTABLE_TBL's stock rows {UI_MENUCOM item, popup table}, read from the firmware image. */
struct menu_row xpp_menu_entries_selectable_rows[SELECTABLE_STOCK_ROWS + XPP_MENU_ENTRIES + 1] = {
    STOCK_ROWS(XPP_STOCK_SELECTABLE_ROW_LIST),
};
/* Stock QUICK_SELECTABLE_TBL resources are zero records; the stock array is
 * followed by other data, so the longer row list needs its own. */
static struct menu_resource selectable_resources[SELECTABLE_STOCK_ROWS + XPP_MENU_ENTRIES] X70_DATA_REGION_LATE(menu_selectable_resources);
FM_HOOK_WORD((unsigned int)quick_selectable_table + ROWS_OFFSET, xpp_menu_entries_selectable_rows, quick_selectable_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)quick_selectable_table + RESOURCES_OFFSET, selectable_resources, quick_selectable_resources, FM_PHASE_STARTUP);

extern const struct xpp_menu_quick_replacement xpp_menu_quick_replacement __attribute__((weak));
static const struct xpp_menu_quick_replacement *quick_replacement;
/* The entry a slot still holding the retired choice shows (retired_default), or -1. */
static int quick_default = -1;

/* The stock item lists an item's parent names (lib/menu-save-data, lib/menu-shooting,
 * lib/menu-setup) and an XPP_MENU_ENTRY's setup_list asks for, by XPP_MENU_SETUP_*
 * value. Each list's rows and resources are repointed the same way as the value lists
 * above, and an entry's row opens the entry's own option table, whose header is the
 * list's stock popups' (their menu index, 8 rows a page, the list as parent). A
 * row's item is read by menucom_request and its child table supplies the list column's
 * value (menu_row_info 0x138af0c). Resource records: word 0 is the page title the
 * list's rows share; the row label is word 1 on the I.Q. page and the SET-UP section
 * list, word 2 on SAVE DATA SET-UP (word 1 is 0 on its four stock rows).
 *   SAVE DATA SET-UP: SETUP_SAVE_TBL (ID 246, menu 0x34b, parent SETUP_TBL), four rows,
 *     e.g. FRAME NO. -> SETUP_FRAME_NO_MEM_TBL (0xeb5648, menu 0x34b).
 *   I.Q.: RECMENU_IMAGE_TBL (ID 46, menu 0x2e, the REC menu's first tab), 18 rows on
 *     three pages of 8; its popups (RECMENU_PIXEL_TBL ...) carry menu 0x2e.
 *   SET-UP sections: SETUP_TBL (ID 51, menu 0x33, the SET-UP tab), seven rows that open
 *     the section lists (USER SETTING .. CONNECTION SETTING). No stock row there opens a
 *     popup, and one with menu 0x33 stays open on MENU/OK (graph board); its option
 *     tables take SAVE DATA SET-UP's popup menu 0x34b, with SETUP_TBL as parent.
 * Elsewhere than on X-Processor 4 (STOCK_ROWS) the stock rows are restated: the boot table walk
 * reads the lists' first rows before any library code runs. */
#define SETUP_SAVE_STOCK_ROWS XPP_STOCK_SETUP_SAVE_ROWS
#define IMAGE_STOCK_ROWS XPP_STOCK_IMAGE_ROWS
#ifdef XPP_MENU_LAYOUT
#define LIST_EXTRA (XPP_MENU_ENTRIES + XPP_MENU_PLACEHOLDERS)
#define ENGINE_LISTS XPP_MENU_LAYOUT_LISTS
#else
#define LIST_EXTRA XPP_MENU_ENTRIES
#if defined(XPP_MENU_BKT) && defined(XPP_SCREEN_ROWS)
#error "XPP_MENU_SETUP_BKT and XPP_MENU_SETUP_SCREEN are the same list number: give one its own before a target declares both"
#endif
#if defined(XPP_STOCK_SECTION_CONNECTION_PROPERTY) && !defined(XPP_MENU_CONNECTION)
/* X-T30 II binds CONNECTION SETTING without the SHOOTING SETTING list.
 * Keep the public list numbering even when the preceding list is absent. */
enum { XPP_MENU_SETUP_CONNECTION = XPP_MENU_SETUP_SHOOTING + 1 };
#endif
#ifdef XPP_STOCK_SECTION_PLAYBACK_PROPERTY
enum { XPP_MENU_SETUP_PLAYBACK = XPP_MENU_SETUP_CONNECTION + 1 };
#define ENGINE_LISTS XPP_MENU_SETUP_PLAYBACK
#elif defined(XPP_MENU_SHOOTING)
#ifndef XPP_STOCK_SECTION_SHOOTING_PAGE_ROWS
#error "XPP_MENU_SHOOTING needs the target's menu_layout.section_lists.shooting"
#endif
#ifdef XPP_MENU_CONNECTION
#ifndef XPP_STOCK_SECTION_CONNECTION_PAGE_ROWS
#error "XPP_MENU_CONNECTION needs the target's menu_layout.section_lists.connection"
#endif
#ifdef XPP_MENU_MOVIE_POSITION
#ifndef XPP_STOCK_SECTION_MOVIE_POSITION_PAGE_ROWS
#error "XPP_MENU_MOVIE_POSITION needs the target's menu_layout.section_lists.movie_position"
#endif
#define ENGINE_LISTS XPP_MENU_SETUP_MOVIE_POSITION
#else
#define ENGINE_LISTS XPP_MENU_SETUP_CONNECTION
#endif
#else
#define ENGINE_LISTS XPP_MENU_SETUP_SHOOTING
#endif
#elif defined(XPP_STOCK_SECTION_CONNECTION_PROPERTY)
#define ENGINE_LISTS XPP_MENU_SETUP_CONNECTION
#elif defined(XPP_MENU_AFMF)
#define ENGINE_LISTS XPP_MENU_SETUP_AFMF
#elif defined(XPP_MENU_BKT)
#define ENGINE_LISTS XPP_MENU_SETUP_BKT
#elif defined(XPP_SCREEN_ROWS)
#define ENGINE_LISTS XPP_MENU_SETUP_SCREEN
#else
#define ENGINE_LISTS XPP_MENU_SETUP_LISTS
#endif
#endif
#define SETUP_ROOT_STOCK_ROWS XPP_STOCK_SETUP_ROOT_ROWS
#ifdef XPP_SETUP_SAVE_EXTRA
#define SETUP_SAVE_EXTRA XPP_SETUP_SAVE_EXTRA
#else
#define SETUP_SAVE_EXTRA LIST_EXTRA
#endif
#ifdef XPP_SETUP_ROOT_EXTRA
#define SETUP_ROOT_EXTRA XPP_SETUP_ROOT_EXTRA
#else
#define SETUP_ROOT_EXTRA LIST_EXTRA
#endif
#ifdef XPP_STOCK_SECTION_LISTS
/* The X-T20 release publishes 14 added rows in SCREEN SET-UP. One row too many refuses every mod row. */
enum { SECTION_EXTRA = 8, SCREEN_EXTRA = 16 };
#ifdef XPP_MENU_LAYOUT
#define SECTION_ROOM(list) ((unsigned int)(list) == XPP_MENU_SETUP_SCREEN ? SCREEN_EXTRA : SECTION_EXTRA)
#elif defined(XPP_STOCK_SECTION_PLAYBACK_PROPERTY)
#define SECTION_ROOM(list) LIST_EXTRA
#else
#define SECTION_ROOM(list) SECTION_EXTRA   /* XPP_MENU_SHOOTING, _CONNECTION and _MOVIE_POSITION: their lists alone */
#endif
/* As STOCK_ROWS: X-Processor 4 restates no stock row, build_list_rows copies them from the firmware's table. */
#ifdef XP4_TARGET
#define SECTION_STOCK_ROWS(...) {ROW_END, 0}
#else
#define SECTION_STOCK_ROWS(...) __VA_ARGS__, {ROW_END, 0}
#endif
#define SECTION_LIST(name, list, table_at, rows_at, resources_at, count, label, index, prefix) \
    struct xpp_menu_list xpp_menu_##name##_node = {list}; \
    struct menu_row FM_Menu_##name##Rows[count + SECTION_ROOM(list) + 1] = {SECTION_STOCK_ROWS(prefix)}; \
    struct menu_resource FM_Menu_##name##Resources[count + SECTION_ROOM(list)]; \
    FM_HOOK_WORD(table_at + ROWS_OFFSET, FM_Menu_##name##Rows, rows_at, FM_PHASE_STARTUP); \
    FM_HOOK_WORD(table_at + RESOURCES_OFFSET, FM_Menu_##name##Resources, resources_at, FM_PHASE_STARTUP);
XPP_STOCK_SECTION_LISTS(SECTION_LIST)
#undef SECTION_LIST
#endif
extern char setup_save_table[], recmenu_image_table[], setup_table[];
extern const struct menu_row setup_save_rows[], recmenu_image_rows[], setup_rows[];
extern const struct menu_resource setup_save_resources[], recmenu_image_resources[], setup_resources[];
struct menu_row xpp_menu_entries_setup_rows[SETUP_SAVE_STOCK_ROWS + SETUP_SAVE_EXTRA + 1] = {
    STOCK_ROWS(XPP_STOCK_SETUP_SAVE_ROW_LIST),
};
struct menu_row xpp_menu_entries_image_rows[IMAGE_STOCK_ROWS + LIST_EXTRA + 1] = {
    STOCK_ROWS(XPP_STOCK_IMAGE_ROW_LIST),
};
struct menu_row xpp_menu_entries_setup_root_rows[SETUP_ROOT_STOCK_ROWS + SETUP_ROOT_EXTRA + 1] = {
    STOCK_ROWS(XPP_STOCK_SETUP_ROOT_ROW_LIST),
};
static struct menu_resource save_resources[SETUP_SAVE_STOCK_ROWS + SETUP_SAVE_EXTRA] X70_DATA_REGION_LATE(menu_save_resources);
struct menu_resource xpp_menu_image_resources[IMAGE_STOCK_ROWS + LIST_EXTRA] X70_DATA_REGION_LATE(menu_xpp_menu_image_resources);
struct menu_resource FM_Menu_setupRootResources[SETUP_ROOT_STOCK_ROWS + SETUP_ROOT_EXTRA] X70_DATA_REGION_LATE(menu_setup_root_resources);
FM_HOOK_WORD((unsigned int)setup_save_table + ROWS_OFFSET, xpp_menu_entries_setup_rows, setup_save_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_save_table + RESOURCES_OFFSET, save_resources, setup_save_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_image_table + ROWS_OFFSET, xpp_menu_entries_image_rows, recmenu_image_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)recmenu_image_table + RESOURCES_OFFSET, xpp_menu_image_resources, recmenu_image_resources, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_table + ROWS_OFFSET, xpp_menu_entries_setup_root_rows, setup_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_table + RESOURCES_OFFSET, FM_Menu_setupRootResources, setup_resources, FM_PHASE_STARTUP);

#if defined(XPP_MENU_LAYOUT) && defined(XPP_SETUP_SCREEN_STOCK_ROWS)
/* Two more SET-UP section lists: SCREEN SET-UP and BUTTON/DIAL SETTING. */
#ifndef XPP_SETUP_SCREEN_POPUP
#define XPP_SETUP_SCREEN_POPUP XPP_MENU_SETUP_POPUP
#endif
#ifndef XPP_SETUP_BUTTONS_POPUP
#define XPP_SETUP_BUTTONS_POPUP XPP_MENU_SETUP_POPUP
#endif
extern char setup_show_table[], setup_button_table[];
struct menu_row xpp_menu_entries_screen_rows[XPP_SETUP_SCREEN_STOCK_ROWS + XPP_MENU_PLACEHOLDERS + 1] = {
    XPP_SETUP_SCREEN_STOCK_ROW_LIST
    {ROW_END, 0},
};
struct menu_row xpp_menu_entries_buttons_rows[XPP_SETUP_BUTTONS_STOCK_ROWS + XPP_MENU_PLACEHOLDERS + 1] = {
    XPP_SETUP_BUTTONS_STOCK_ROW_LIST
    {ROW_END, 0},
};
static struct menu_resource screen_resources[XPP_SETUP_SCREEN_STOCK_ROWS + XPP_MENU_PLACEHOLDERS];
static struct menu_resource buttons_resources[XPP_SETUP_BUTTONS_STOCK_ROWS + XPP_MENU_PLACEHOLDERS];
FM_HOOK_WORD((unsigned int)setup_show_table + 0x10, xpp_menu_entries_screen_rows, XPP_SETUP_SCREEN_ROWS, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_show_table + 0x14, screen_resources, XPP_SETUP_SCREEN_RESOURCES, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_button_table + 0x10, xpp_menu_entries_buttons_rows, XPP_SETUP_BUTTONS_ROWS, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_button_table + 0x14, buttons_resources, XPP_SETUP_BUTTONS_RESOURCES, FM_PHASE_STARTUP);
#endif

#ifdef XPP_MENU_AFMF
#ifndef XPP_MENU_AFMF_EXTRA
#define XPP_MENU_AFMF_EXTRA 8
#endif
struct xpp_menu_list xpp_menu_afmf_node = { XPP_MENU_SETUP_AFMF };
struct menu_row xpp_menu_entries_afmf_rows[XPP_AFMF_STOCK_ROWS + XPP_MENU_AFMF_EXTRA + 1] = {
    XPP_AFMF_STOCK_ROW_LIST
    {ROW_END, 0},
};
static struct menu_resource afmf_resources[XPP_AFMF_STOCK_ROWS + XPP_MENU_AFMF_EXTRA];
FM_HOOK_WORD(XPP_AFMF_TABLE + 0x10u, xpp_menu_entries_afmf_rows, XPP_AFMF_ROWS, FM_PHASE_STARTUP);
FM_HOOK_WORD(XPP_AFMF_TABLE + 0x14u, afmf_resources, XPP_AFMF_RESOURCES, FM_PHASE_STARTUP);
#endif

#if !defined(XPP_MENU_LAYOUT) && defined(XPP_SCREEN_ROWS)
/* SET UP > SCREEN SET-UP from the target's declared list (X-Processor 4): setup_show_table (a target symbol), its
 * XPP_SCREEN_STOCK_COUNT {key, child} rows XPP_SCREEN_STOCK_ROWS at XPP_SCREEN_ROWS ended by the row-end key, and
 * its resource records at XPP_SCREEN_RESOURCES with the row label in word 2; XPP_SCREEN_LIST_HEAD is generated from
 * menu_layout.list_heads.screen. The list holds XPP_MENU_SCREEN_EXTRA rows beyond its stock rows (list_room). */
#if !defined(XPP_SCREEN_STOCK_ROWS) || !defined(XPP_SCREEN_STOCK_COUNT) || !defined(XPP_SCREEN_RESOURCES) || \
    !defined(XPP_SCREEN_LIST_HEAD)
#error "a target that declares XPP_SCREEN_ROWS declares the whole SCREEN SET-UP list"
#endif
#ifndef XPP_MENU_SCREEN_EXTRA
#define XPP_MENU_SCREEN_EXTRA 8
#endif
extern char setup_show_table[];
struct xpp_menu_list xpp_menu_screen_node = { XPP_MENU_SETUP_SCREEN };
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-braces"     /* the target's rows are a flat {key, child} word list */
struct menu_row xpp_menu_entries_screen_rows[XPP_SCREEN_STOCK_COUNT + XPP_MENU_SCREEN_EXTRA + 1] = {
    XPP_SCREEN_STOCK_ROWS,
    {ROW_END, 0},
};
#pragma GCC diagnostic pop
static struct menu_resource screen_resources[XPP_SCREEN_STOCK_COUNT + XPP_MENU_SCREEN_EXTRA];
FM_HOOK_WORD((unsigned int)setup_show_table + ROWS_OFFSET, xpp_menu_entries_screen_rows, XPP_SCREEN_ROWS,
             FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)setup_show_table + RESOURCES_OFFSET, screen_resources, XPP_SCREEN_RESOURCES,
             FM_PHASE_STARTUP);
#endif

static const struct xpp_menu_stock_list lists[ENGINE_LISTS] = {
    [0] = {setup_save_table, setup_save_resources, SETUP_SAVE_STOCK_ROWS, 2, XPP_SETUP_OPTION_HEAD,
     xpp_menu_entries_setup_rows, save_resources, setup_save_rows},
    [1] = {recmenu_image_table, recmenu_image_resources, IMAGE_STOCK_ROWS, 1, XPP_IMAGE_OPTION_HEAD,
     xpp_menu_entries_image_rows, xpp_menu_image_resources, recmenu_image_rows},
    [2] = {setup_table, setup_resources, SETUP_ROOT_STOCK_ROWS, 1, XPP_SETUP_ROOT_OPTION_HEAD,
     xpp_menu_entries_setup_root_rows, FM_Menu_setupRootResources, setup_rows},
#ifdef XPP_STOCK_SECTION_LISTS
#define SECTION_LIST(name, list, table_at, rows_at, resources_at, count, label, index, prefix) \
    [list - 1] = {(char *)table_at, (const struct menu_resource *)resources_at, count, label, \
                  {index}, FM_Menu_##name##Rows, FM_Menu_##name##Resources, (const struct menu_row *)rows_at},
    XPP_STOCK_SECTION_LISTS(SECTION_LIST)
#undef SECTION_LIST
#endif
#if defined(XPP_MENU_LAYOUT) && defined(XPP_SETUP_SCREEN_STOCK_ROWS)
    [3] = {setup_button_table, (const struct menu_resource *)XPP_SETUP_BUTTONS_RESOURCES,
     XPP_SETUP_BUTTONS_STOCK_ROWS, 2,
     { XPP_SETUP_BUTTONS_POPUP }, xpp_menu_entries_buttons_rows, buttons_resources, (const struct menu_row *)XPP_SETUP_BUTTONS_ROWS},
    [5] = {setup_show_table, (const struct menu_resource *)XPP_SETUP_SCREEN_RESOURCES, XPP_SETUP_SCREEN_STOCK_ROWS, 2,
     { XPP_SETUP_SCREEN_POPUP }, xpp_menu_entries_screen_rows, screen_resources, (const struct menu_row *)XPP_SETUP_SCREEN_ROWS},
#endif
#if !defined(XPP_MENU_LAYOUT) && defined(XPP_SCREEN_ROWS)
    [XPP_MENU_SETUP_SCREEN - 1] = {setup_show_table, (const struct menu_resource *)XPP_SCREEN_RESOURCES,
     XPP_SCREEN_STOCK_COUNT, 2, XPP_SCREEN_LIST_HEAD, xpp_menu_entries_screen_rows, screen_resources,
     (const struct menu_row *)XPP_SCREEN_ROWS},
#endif
#ifdef XPP_MENU_AFMF
    [XPP_MENU_SETUP_AFMF - 1] = {(char *)XPP_AFMF_TABLE, (const struct menu_resource *)XPP_AFMF_RESOURCES, XPP_AFMF_STOCK_ROWS, 1,
     { XPP_MENU_AFMF_INDEX }, xpp_menu_entries_afmf_rows, afmf_resources, (const struct menu_row *)XPP_AFMF_ROWS},
#endif
};
extern const struct xpp_menu_stock_list xpp_menu_buttons_list __attribute__((weak));
extern const struct xpp_menu_stock_list xpp_menu_movie_list __attribute__((weak));
#if defined(XPP_MENU_LAYOUT) || defined(XPP_MENU_BKT)
extern const struct xpp_menu_stock_list xpp_menu_bkt_list __attribute__((weak));
#endif
static const struct xpp_menu_stock_list *list_of(unsigned int setup)
{
    if (setup == XPP_MENU_SETUP_BUTTONS)
#if defined(XPP_MENU_LAYOUT) && defined(XPP_SETUP_SCREEN_STOCK_ROWS)
        return &lists[3];
#else
        return &xpp_menu_buttons_list;
#endif
    if (setup == XPP_MENU_SETUP_MOVIE) return &xpp_menu_movie_list;
#if defined(XPP_MENU_LAYOUT) || defined(XPP_MENU_BKT)
    if (setup == XPP_MENU_SETUP_BKT) return &xpp_menu_bkt_list;
#endif
    return setup >= 1 && setup <= ENGINE_LISTS && lists[setup - 1].table ? &lists[setup - 1] : 0;
}
/* The list whose rows list l shows after its stock rows: itself, but for the movie position's MOVIE SETTING, which
 * repeats the rows of the still menu's MOVIE SETTING. */
static unsigned int rows_list(unsigned int l)
{
#ifdef XPP_MENU_MOVIE_POSITION
    if (l == XPP_MENU_SETUP_MOVIE_POSITION) return XPP_MENU_SETUP_MOVIE;
#endif
    return l;
}
/* The list entry e's row popup goes back to: its own (SAVE DATA SET-UP for one without), or, once the movie position's
 * MOVIE SETTING was the open table, that list for the rows it repeats (home_movie_popups). */
#ifdef XPP_MENU_MOVIE_POSITION
static unsigned char movie_list_open = XPP_MENU_SETUP_MOVIE;
#endif
static const struct xpp_menu_stock_list *popup_list(unsigned int e)
{
    unsigned int l = setup_of(e);
#ifdef XPP_MENU_MOVIE_POSITION
    if (l == XPP_MENU_SETUP_MOVIE) l = movie_list_open;
#endif
    return list_of(l ? l : XPP_MENU_SETUP_SAVE_DATA);
}
/* Entries awaiting their first value publication, in entry order by stock table.
 * List membership is fixed after layout. Live visibility and catalog queries
 * still run through their existing paths. A zero link ends the list. */
struct stock_value_list {
    unsigned int table;
    unsigned char first;
};
static struct stock_value_list stock_value_lists[ENGINE_LISTS];
static unsigned char stock_value_next[XPP_MENU_ENTRIES];
static unsigned int stock_value_list_count;

/* Refusal preserves the startup pointer hooks and restores only their mod-owned
 * arrays. Never rewrite a stock table header after boot. */
static void refuse_menu(void)
{
    unsigned int i, l;
    const struct xpp_menu_stock_list *list;
    if (refused) return;
    refused = 1;
    for (i = 0; i < FUNC_STOCK_ROWS; ++i) {
        xpp_menu_entries_func_rows[i] = setup_func_set_rows[i];
        func_resources[i] = setup_func_set_resources[i];
    }
    xpp_menu_entries_func_rows[FUNC_STOCK_ROWS] = (struct menu_row){ROW_END, 0};
    for (i = 0; i < FUNC_STOCK_ROWS + XPP_MENU_ENTRIES; ++i) {
        fn_entry_by_row[i] = 0;
        fn_stock_row_by_row[i] = i < FUNC_STOCK_ROWS ? i + 1 : 0;
    }
    for (i = 0; i < QUICK_STOCK_ROWS; ++i) {
        xpp_menu_entries_quick_rows[i] = quick_menu_item_rows[i];
        quick_resources[i] = quick_menu_item_resources[i];
    }
    xpp_menu_entries_quick_rows[QUICK_STOCK_ROWS] = (struct menu_row){ROW_END, 0};
    for (i = 0; i < SELECTABLE_STOCK_ROWS; ++i) {
        xpp_menu_entries_selectable_rows[i] = quick_selectable_rows[i];
        selectable_resources[i] = quick_selectable_resources[i];
    }
    xpp_menu_entries_selectable_rows[SELECTABLE_STOCK_ROWS] = (struct menu_row){ROW_END, 0};
    for (l = 1; l <= ENGINE_LISTS; ++l) {
        list = list_of(l);
        if (!list) continue;
        for (i = 0; i < list->stock_rows; ++i) {
            list->rows[i] = list->stock_row_source[i];
            list->resources[i] = list->stock_resources[i];
        }
        list->rows[list->stock_rows] = (struct menu_row){ROW_END, 0};
    }
    if (xpp_menu_stock_copy) xpp_menu_stock_copy();
    for (i = 0; i < XPP_MENU_ENTRIES; ++i)
        xpp_menu_fn_owned[i] = xpp_menu_q_owned[i] = 0;
    xpp_entries = item_entries = entries = page_count = flat_count = 0;
    xpp_menu_values_used = 0;
    chooser = 0;
    pending_fn_mask = 0;
    ready = 1;
}

#ifdef XPP_MENU_LAYOUT
/* Rows list l may hold beyond its stock rows: the engine's entries (and pages) on the three
 * stock lists, all of its entries on BUTTON/DIAL SETTING and the movie tab, and the
 * placeholders alone on the layout's own lists (their rows and resources are sized for them). */
static unsigned int list_extra(unsigned int l)
{
#ifdef XPP_MENU_AFMF
    if (l == XPP_MENU_SETUP_AFMF) return XPP_MENU_AFMF_EXTRA;
#endif
#ifdef XPP_STOCK_SECTION_LISTS
    if (l >= XPP_MENU_SETUP_SCREEN) return SECTION_ROOM(l);
#endif
    if (l == XPP_MENU_SETUP_SCREEN || l == XPP_MENU_SETUP_BUTTONS) return XPP_MENU_PLACEHOLDERS;
    if (l == XPP_MENU_SETUP_SAVE_DATA) return SETUP_SAVE_EXTRA;
    if (l == XPP_MENU_SETUP_ROOT) return SETUP_ROOT_EXTRA;
    if (l == XPP_MENU_SETUP_MOVIE)
#ifdef XPP_MOVIE_MENU_EXTRA
        return XPP_MOVIE_MENU_EXTRA;
#else
        return XPP_MENU_ENTRIES;   /* the movie mod's own rows array */
#endif
    return LIST_EXTRA;
}
static unsigned int list_room(unsigned int l) { return list_extra(l); }
#else
static unsigned int list_room(unsigned int l)
{
#ifdef XPP_SCREEN_ROWS
    if (l == XPP_MENU_SETUP_SCREEN) return XPP_MENU_SCREEN_EXTRA;
#endif
#ifdef XPP_MENU_SHOOTING
    if (l == XPP_MENU_SETUP_SHOOTING) return SECTION_EXTRA;
#ifdef XPP_MENU_CONNECTION
    if (l == XPP_MENU_SETUP_CONNECTION) return SECTION_EXTRA;
#endif
#ifdef XPP_MENU_MOVIE_POSITION
    if (l == XPP_MENU_SETUP_MOVIE_POSITION) return SECTION_EXTRA;
#endif
#endif
#ifdef XPP_MENU_AFMF
    if (l == XPP_MENU_SETUP_AFMF) return XPP_MENU_AFMF_EXTRA;
#else
    (void)l;
    if (l == XPP_MENU_SETUP_SAVE_DATA) return SETUP_SAVE_EXTRA;
    if (l == XPP_MENU_SETUP_ROOT) return SETUP_ROOT_EXTRA;
#ifdef XPP_MOVIE_MENU_EXTRA
    if (l == XPP_MENU_SETUP_MOVIE) return XPP_MOVIE_MENU_EXTRA;
#endif
#endif
    return LIST_EXTRA;
}
#endif

/* Item pages: a page's row in its parent list opens xpp_menu_pages[p], a list table
 * like SETUP_SAVE_TBL (menu 0x34b, rows are menu items, 8 rows a page) whose parent
 * is the opening list. The menu index selects the screen, and the list screen draws
 * the rows of menu_table_by_key(the index's low byte) (stock keys: I.Q. 0x2e, SETUP_TBL
 * 0x33, SETUP_SAVE_TBL 0x4b, USER SETTING 0x46 for menus 0x2e, 0x33, 0x34b, 0x346):
 * while a page or one of its rows' popups is the open table, key 0x4b answers the page
 * (graph board: without it the page drew SAVE DATA SET-UP's rows; with an index of its
 * own, 0x7f40, the screen of key 0x40, DRIVE SETTING, which did not close). Its rows are the page's items, each opening the item's option
 * table (menu 0x34b, the page as parent); resource records copy SETUP_SAVE_TBL's
 * first, with the page title in word 0 and the row label in word 2. Pages open from
 * SAVE DATA SET-UP and the SET-UP section list, whose sub-screens use menu 0x34b. */
enum {
    PAGE_MENU = XPP_PAGE_INDEX, PAGE_LABEL_WORD = 2,
    PAGE_KEY = XPP_PAGE_KEY,       /* the key menu_table_by_key answers with SETUP_SAVE_TBL */
};
struct menu_table xpp_menu_pages[XPP_MENU_PAGES];
/* The pages' rows are a global symbol so audit.stock_reads can name them (stock menu readers). */
#define page_rows xpp_menu_page_rows
/* Page openers with a value use a one-row native display table. The real page
 * stays a property-6 list; only the opener's child is swapped during push. */
struct menu_table FM_Menu_pageCaptions[XPP_MENU_PAGES];
static unsigned short page_caption_slots[XPP_MENU_PAGES];
const struct menu_row FM_Menu_captionRows[] = {{0, 0}, {ROW_END, 0}};
static XPP_MENU_TEXT(empty_page_caption, "");
static unsigned int page_value_resource(const struct xpp_menu_item *owned)
{
    unsigned int resource = owned->value_resource_fn(owned);
    return resource ? resource : XPP_MENU_TEXT_WORD(empty_page_caption);
}
static struct menu_row *caption_swapped;
static unsigned int caption_child_saved, caption_parent;
static void restore_caption_child(void)
{
    if (caption_swapped) caption_swapped->child = caption_child_saved;
    caption_swapped = 0;
}
static const struct menu_table *caption_child(const struct xpp_menu_item *owned,
                                              const struct menu_table *child)
{
    unsigned int e, p, slot;
    struct menu_table *display;
    if (!owned->value_resource_fn) return child;
    if (owned->page) {
        p = (unsigned int)page_index(owned);
        if (p >= page_count || !page_caption_slots[p]) return child;
        slot = page_caption_slots[p] - 1;
        display = &FM_Menu_pageCaptions[p];
        *display = *child;
        display->property = (unsigned short)(PAGE_ID + p);
    } else {
        for (e = xpp_entries; e < entries && item(e) != owned; ++e) {}
        if (e == entries || !owned->open_page) return child;
        slot = value_slot(e, 0);
        display = &xpp_menu_setup_options[e];
        *display = *child;
        display->property = (unsigned short)entry_property(e);
        display->id = ENTRY_SETUP_ID + 2 * e;
    }
    display->rows = FM_Menu_captionRows;
    display->resources = &setup_option_resources[slot];
    return display;
}

#ifdef XPP_MENU_IQ_PAGES
#ifndef XPP_MENU_LAYOUT
#error "XPP_MENU_IQ_PAGES needs XPP_MENU_LAYOUT (page layouts)"
#endif
/* Rows a page holds: its entries, its sub-pages and its layout's placeholders (x100f-212: 24). */
#ifndef XPP_MENU_PAGE_ROWS
#define XPP_MENU_PAGE_ROWS (XPP_MENU_ENTRIES + XPP_MENU_PAGES)
#endif
enum { PAGE_ROWS = XPP_MENU_PAGE_ROWS };
#ifdef FM_XT20_STOCK_MENU
/* An entry and a child page each belong to at most one static page.
 * Reserve extra room for layout placeholders and one terminator per page. */
enum { PAGE_RESOURCE_POOL = XPP_MENU_ENTRIES + XPP_MENU_PAGES + XPP_MENU_PLACEHOLDERS };
struct menu_row page_rows[PAGE_RESOURCE_POOL + XPP_MENU_PAGES] X70_DATA_REGION_LATE(menu_page_rows);
struct menu_resource FM_Menu_pageResources[PAGE_RESOURCE_POOL] X70_DATA_REGION_LATE(menu_page_resources);
static unsigned short page_capacity[XPP_MENU_PAGES], page_offset[XPP_MENU_PAGES];
#define PAGE_ROW_RECORDS(p) (&page_rows[page_offset[p] + (p)])
#define PAGE_RESOURCE_RECORDS(p) (&FM_Menu_pageResources[page_offset[p]])
#define PAGE_CAPACITY(p) page_capacity[p]
#endif

static int rec_tab_list(unsigned int list)
{
#if defined(XPP_MENU_AFMF) || defined(XPP_STOCK_SECTION_LISTS)
    if (list == XPP_MENU_SETUP_AFMF) return 1;
#endif
#ifdef XPP_STOCK_SECTION_SHOOTING_PROPERTY
    if (list == XPP_MENU_SETUP_SHOOTING) return 1;
#endif
    return list == XPP_MENU_SETUP_IMAGE;
}

/* X-T20 uses the stock sub-list renderer and its word 2 label across REC
 * and SET UP. Other targets keep their REC tab's index and word 1 label
 * so stock LEFT restores the parent screen. */
static unsigned int page_menu(unsigned int p)
{
#ifdef FM_XT20_STOCK_MENU
    (void)p;
    return PAGE_MENU;
#else
    return rec_tab_list(page_list[p]) ? list_of(page_list[p])->popup.index : PAGE_MENU;
#endif
}
static unsigned int page_label_word(unsigned int p)
{
    return page_menu(p) == PAGE_MENU ? PAGE_LABEL_WORD : 1;
}
static struct menu_resource page_record(unsigned int p, unsigned int label)
{
    struct menu_resource record = page_label_word(p) == 1 ? list_of(page_list[p])->stock_resources[0]
                                                          : setup_save_resources[0];
    record.words[0] = TAG | page_title_label(p);
    record.words[page_label_word(p)] = TAG | label;
    return record;
}
#else
/* Rows a page holds: by default every entry and every other page; a target header may bound it
 * (a page with more rows sets STATUS_TOO_MANY). */
#ifndef XPP_MENU_PAGE_ROWS
#define XPP_MENU_PAGE_ROWS (XPP_MENU_ENTRIES + XPP_MENU_PAGES - 1)
#endif
enum { PAGE_ROWS = XPP_MENU_PAGE_ROWS };
#ifdef XPP_REC_PAGE_INDEX
/* Targets whose stock REC menu opens kind-8 sub-pages (without XPP_MENU_IQ_PAGES) use a
 * REC-mode sub-page index for pages rooted under REC tabs so stock's REC half-press S1
 * exit and menu-close handlers accept them, while SET-UP pages keep PAGE_MENU. */
static unsigned int rec_page_root_list(unsigned int p)
{
    unsigned int depth = 0, e;
    const struct xpp_menu_item *node = pages[p];
    while (node && depth++ < 4) {
        const struct xpp_menu_item *prev = node;
        if (node->parent) return node->parent->list;
        if (node->parent_item) { node = node->parent_item; continue; }
        if (page_opener && page_opener->open_page == node) { node = page_opener; continue; }
        if (page_openers[p] && page_openers[p]->open_page == node) { node = page_openers[p]; continue; }
        for (e = xpp_entries; e < entries; ++e)
            if (item(e)->open_page == node) { node = item(e); break; }
        if (node == prev) break;
    }
    return XPP_MENU_SETUP_SAVE_DATA;
}
static int rec_page_is_rec(unsigned int p)
{
    return xpp_menu_rec_list(rec_page_root_list(p));
}
static unsigned int rec_page_index(unsigned int p)
{
#if defined(XPP_REC_PAGE_INDEX_SHOOTING) && defined(XPP_MENU_SHOOTING)
    if (rec_page_root_list(p) == XPP_MENU_SETUP_SHOOTING) return XPP_REC_PAGE_INDEX_SHOOTING;
#endif
    return rec_page_is_rec(p) ? XPP_REC_PAGE_INDEX : PAGE_MENU;
}
#endif
#endif

#ifndef PAGE_CAPACITY
struct menu_row page_rows[XPP_MENU_PAGES][PAGE_ROWS + 1] X70_DATA_REGION_LATE(menu_page_rows);
struct menu_resource FM_Menu_pageResources[XPP_MENU_PAGES][PAGE_ROWS] X70_DATA_REGION_LATE(menu_page_resources);
#define PAGE_ROW_RECORDS(p) page_rows[p]
#define PAGE_RESOURCE_RECORDS(p) FM_Menu_pageResources[p]
#define PAGE_CAPACITY(p) PAGE_ROWS
#endif

/* Host-only capacity ABI: compile the selected target's actual storage bounds
 * beside the declaration layout; verification never executes menu callbacks. */
#ifdef XPP_MENU_CAPACITY_CHECK
const unsigned int xpp_menu_capacity_contract[]
__attribute__((used, aligned(4), section(".xpp.menu_capacity_layout"))) = {
    0x4d435058u, 7, sizeof(struct xpp_menu_entry),
    __builtin_offsetof(struct xpp_menu_entry, count),
    __builtin_offsetof(struct xpp_menu_entry, capacity),
    XPP_MENU_VALUES, XPP_MENU_ENTRIES, XPP_MENU_PAGES, VALUE_POOL,
#ifdef XPP_MENU_IQ_PAGES
    sizeof(struct xpp_menu_layout),
    __builtin_offsetof(struct xpp_menu_layout, rows),
    __builtin_offsetof(struct xpp_menu_layout, count),
    sizeof(struct xpp_menu_layout_row),
    __builtin_offsetof(struct xpp_menu_layout_row, page), XPP_MENU_PAGE_LAYOUTS,
#else
    0, 0, 0, 0, 0, 0,
#endif
    sizeof(struct xpp_menu_item), __builtin_offsetof(struct xpp_menu_item, value_resource_fn),
    ASSIGNABLE_MAX, __builtin_offsetof(struct xpp_menu_entry, assignment_exclusions),
    __builtin_offsetof(struct xpp_menu_item, assignment_exclusions),
    __builtin_offsetof(struct xpp_menu_item, choice_values),
    PAGE_ROWS, __builtin_offsetof(struct xpp_menu_entry, parent_item),
#ifdef XPP_MENU_DYNAMIC
    __builtin_offsetof(struct xpp_menu_dynamic, capacity), __builtin_offsetof(struct xpp_menu_dynamic, item),
    __builtin_offsetof(struct xpp_menu_dynamic, unregistered_choices),
#else
    0, 0, 0,
#endif
};
#endif

#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
/* The legacy renderer uses bit 20 to distinguish inline strings from TAG. */
enum { RAW_TEXT_TAG = TAG | (1u << 20) };
#endif

static void append_row(const struct xpp_menu_stock_list *list, unsigned int *n, unsigned int key,
                       const struct menu_table *child, unsigned int label)
{
    struct menu_resource *row = &list->resources[list->stock_rows + *n];
    list->rows[list->stock_rows + *n] = (struct menu_row){ key, (unsigned int)child };
    *row = list->stock_resources[0];
    row->words[list->label_word] = TAG | label;
#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
    if (list == list_of(XPP_MENU_SETUP_RAW_CONVERSION))
        row->words[list->label_word] = RAW_TEXT_TAG | label;
#endif
    ++*n;
}

/* Q/Fn resource icon words: the IMAGE SIZE row's icon in the Fn value list (word 1) and in the
 * Q value list (word 4), read from the firmware image by lib/menu/xpp-layout
 * (menu_layout.image_size_rows). An entry's fn_icon and quick_list_icon replace them. */
#define ICON_IMAGE_SIZE XPP_FN_ENTRY_ICON
#define ICON_IMAGE_SIZE_QUICK XPP_QUICK_ENTRY_ICON

static unsigned int fn_icon_of(unsigned int e)
{
    unsigned int icon = is_item(e) ? item(e)->icon_resource : entry(e)->fn_icon;
    return icon ? icon : ICON_IMAGE_SIZE;
}

static unsigned int quick_list_icon_of(unsigned int e)
{
    unsigned int icon = is_item(e) ? item(e)->icon_resource : entry(e)->quick_list_icon;
    return icon ? icon : ICON_IMAGE_SIZE_QUICK;
}

static unsigned int assignment_title_of(unsigned int e)
{
    return is_item(e) && item(e)->assignment_title_resource ?
        item(e)->assignment_title_resource : TAG | title_label(e);
}

static unsigned int quick_value_icon(unsigned int e, unsigned int v)
{
    const unsigned int *icons = is_item(e) ? item(e)->quick_icons : entry(e)->quick_icons;
    unsigned int icon = icons ? icons[v] : 0;
    return icon ? icon : ICON_TAG | value_label(e, v);
}

/* Value v of entry e into its pool slot: the label, the three resource records, and the slot's renderer. */
static void render_value(unsigned int e, unsigned int v)
{
    if (is_item(e) && item(e)->dynamic_choices)
        copy_label(labels[value_label(e, v)], item(e)->dynamic_choices->label(item(e), v));
    else if (is_item(e)) copy_label(labels[value_label(e, v)], item(e)->choice_labels[v]);
    else if (entry(e)->values) copy_label(labels[value_label(e, v)], entry(e)->values[v]);
    else {
        entry(e)->format(v, labels[value_label(e, v)]);
        labels[value_label(e, v)][XPP_MENU_LABEL - 1] = 0;
    }
    value_rows_of(e)[v].key = v;
    setup_option_resources[value_slot(e, v)] = (struct menu_resource){{
        !is_item(e) && entry(e)->popup_kind ? TAG | title_label(e) : 0,
        TAG | value_label(e, v), TAG | value_label(e, v), 0,
        /* word 4: the drum column's small labels (stock's drums give icons there, 0xff000773..; a text id draws too) */
        !is_item(e) && entry(e)->popup_kind ? TAG | value_label(e, v) : 0, 0 }};
#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
    if (setup_of(e) == XPP_MENU_SETUP_RAW_CONVERSION) {
        unsigned int word = RAW_TEXT_TAG | value_label(e, v);
        setup_option_resources[value_slot(e, v)] = (struct menu_resource){{0, word}};
    }
#endif
    if (is_item(e) && menu_mode()) {
        const struct xpp_menu_item *owned = item(e);
        unsigned int resource = owned->choice_resource_fn ? owned->choice_resource_fn(owned, v) : 0;
        if (resource) {
            setup_option_resources[value_slot(e, v)].words[1] = resource;
            setup_option_resources[value_slot(e, v)].words[2] = resource;
        }
        /* shown() supplies the live list caption independently of the
         * complete set of option labels the chooser needs. */
    }
    quick_resources_of[value_slot(e, v)] = (struct menu_resource){{
        assignment_title_of(e), 0, TAG | value_label(e, v), 0,
        quick_value_icon(e, v), 0 }};
    value_entry[value_slot(e, v)] = (unsigned char)e;
}

/* Whether e may write its value list's slots: not while another row's popup, chooser or Q table of that list is
 * open (always for a list of its own). */
static int may_hold_values(unsigned int e)
{
    int open = open_entry();
    return open < 0 || (unsigned int)open == e || catalog_of[open] != catalog_of[e];
}

/* Entry e's values in the open chooser's records. Runs where refresh_entry runs: the `ui` task. */
static void chooser_records(unsigned int e)
{
    unsigned int v, count = count_of(e);
#ifdef FM_BUTTONS_TAKE_WORDED_SETTINGS
    const unsigned int title = assignment_title_of(e);  /* HALATION COLOR: no page above it says whose COLOR */
#else
    const unsigned int title = TAG | title_label(e);
#endif
    for (v = 0; v < count && v < XPP_MENU_VALUES; ++v) {
        unsigned int word = TAG | value_label(e, v);
        if (is_item(e) && item(e)->choice_resource_fn && menu_mode()) {
            unsigned int resource = item(e)->choice_resource_fn(item(e), v);
            if (resource) word = resource;
        }
        chooser_resources[v] = (struct menu_resource){{ title, 0, word, 0, word, 0 }};
    }
}

static void refresh_entry(unsigned int e)
{
    const unsigned int c = catalog_of[e];
    unsigned int v, count = is_item(e) && !values_shown[c] ? 0 : count_of(e);
    unsigned int option_index, rows_per_page = XPP_LIST_ROWS_PER_PAGE;
    int page = page_of(e);
    const struct xpp_menu_stock_list *list;
    copy_label(labels[title_label(e)], is_item(e) ? item(e)->label : entry(e)->title);
    if (may_hold_values(e)) {
        caption_active[c] = 0;
        for (v = 0; v < count; ++v) render_value(e, v);
        value_rows_of(e)[count] = (struct menu_row){ROW_END, 0};
        values_holder[c] = (unsigned char)(e + 1);
    }
    if (chooser == (int)e + 1) chooser_records(e);
    xpp_menu_choosers[e] = XPP_MENU_TABLE(
        XPP_CHOOSER_INDEX, (unsigned short)entry_property(e), XPP_CHOOSER_ROWS_PER_PAGE, 0, value_rows_of(e),
        chooser_resources, XPP_CHOOSER_ID, XPP_CHOOSER_KIND, XPP_CHOOSER_FLAGS);
    xpp_menu_quick[e] = XPP_MENU_TABLE(
        XPP_QUICK_INDEX, (unsigned short)entry_property(e), XPP_QUICK_ROWS_PER_PAGE,
        (unsigned int)quick_selectable_table, value_rows_of(e), &quick_resources_of[value_base[e]], ENTRY_QUICK_ID + 2 * e,
        XPP_QUICK_KIND, XPP_QUICK_FLAGS);
    list = popup_list(e);
    option_index = page >= 0 ? PAGE_MENU : list->popup.index;
    /* A row on the SET-UP section list itself (QUICK START, MENU THEME) opens the class-4 sub-list popup with
     * SETUP_TBL's own key (x100f-212.h XPP_MENU_SETUP_ROOT_POPUP): with the sub-lists' index the popup looks up a
     * cursor row that list does not have and draws no choices (camera 2026-11-27: six empty rows). */
#if XPP_MENU_SETUP_ROOT_POPUP != XPP_MENU_SETUP_POPUP
    if (page < 0 && setup_of(e) == XPP_MENU_SETUP_ROOT) option_index = XPP_MENU_SETUP_ROOT_POPUP;
#endif
#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
    if (setup_of(e) == XPP_MENU_SETUP_RAW_CONVERSION)
        rows_per_page = XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS;
#endif
#ifdef XPP_MENU_IQ_PAGES
    /* Stock resolves a popup's choices through the low byte of its index.
     * Use the owning page's key so lookup finds that page and its child. */
    if (page >= 0) option_index = page_menu((unsigned int)page);
#elif defined(XPP_REC_PAGE_INDEX)
    if (page >= 0) option_index = rec_page_index((unsigned int)page);
#endif
    xpp_menu_setup_options[e] = XPP_MENU_TABLE(
        (unsigned short)option_index, (unsigned short)entry_property(e),
        rows_per_page,
        page >= 0 ? (unsigned int)&xpp_menu_pages[page] : (unsigned int)list->table,
        value_rows_of(e), &setup_option_resources[value_base[e]], ENTRY_SETUP_ID + 2 * e,
        !is_item(e) && entry(e)->popup_kind ? entry(e)->popup_kind : page >= 0 ? XPP_PAGE_KIND : XPP_HEAD_KIND(list->popup),
        page >= 0 ? XPP_PAGE_FLAGS : XPP_HEAD_FLAGS(list->popup));
    if (custom_save_after_key_of(e)) {
        const struct xpp_menu_stock_list *custom = custom_save_list();
        xpp_menu_custom_save_options[e] = XPP_MENU_TABLE(
            (unsigned short)custom->popup.index, (unsigned short)entry_property(e), XPP_LIST_ROWS_PER_PAGE,
            (unsigned int)custom->table, value_rows_of(e), &setup_option_resources[value_base[e]],
            CUSTOM_SAVE_ID + e, XPP_HEAD_KIND(custom->popup), XPP_HEAD_FLAGS(custom->popup));
    }
    if (!count && is_item(e) && item(e)->value_resource_fn) {
        xpp_menu_setup_options[e].rows = FM_Menu_captionRows;
        xpp_menu_setup_options[e].resources = &setup_option_resources[value_base[e]];
        return;
    }
    if (!count) {                   /* an action row's child: a 0-row table, as stock FORMAT's */
        xpp_menu_setup_options[e].rows = 0;
        xpp_menu_setup_options[e].resources = 0;
        return;                     /* no popup for a valueless row */
    }
}

/* A catalog item's count now: a catalog may grow after the tables were built (a binding provider
 * enrolled at boot adds FUNCTION choices). 0, or -28 when the count does not fit. */
static int recount_catalog(unsigned int e)
{
    unsigned int previous = xpp_menu_status;
    unsigned int count = choices_count(item(e));
    if (xpp_menu_status != previous || (xpp_menu_status & STATUS_TOO_MANY)) return -28;
    item_counts[e - xpp_entries] = count;
    return 0;
}

static int refresh_catalog(unsigned int e)
{
    if (is_item(e) && item(e)->dynamic_choices && recount_catalog(e)) return -28;
    refresh_entry(e);
    return 0;
}

/* Put an entry's values in its tables; called in the menu modes only. */
static int show_values(unsigned int e)
{
    values_shown[catalog_of[e]] = 1;
    return refresh_catalog(e);
}

#ifdef XPP_MENU_IQ_PAGES
static void layout_page(unsigned int p);
#endif
static void refresh_page_tree(unsigned int p, unsigned int depth);
/* With the menu closed, context-dependent visibility is not observable. Keep
 * potentially nonempty aliases published until their opener can supply context. */
static int page_has_declared_rows(unsigned int p, unsigned int depth)
{
    unsigned int e, q;
    if (depth >= 4) return 0;
    for (e = 0; e < entries; ++e)
        if (entry_published(e) && page_of(e) == (int)p && (!is_item(e) || !item(e)->open_page ||
            page_has_declared_rows((unsigned int)page_index(item(e)->open_page), depth + 1))) return 1;
    for (q = 0; q < page_count; ++q)
#ifdef XPP_MENU_IQ_PAGES
        if (page_parent[q] == (int)p && page_has_declared_rows(q, depth + 1)) return 1;
#else
        if (pages[q]->parent_item == pages[p] && page_has_declared_rows(q, depth + 1)) return 1;
#endif
    return 0;
}
#if defined(XPP_MENU_IQ_PAGES) && defined(FM_XT20_STOCK_MENU)
/* Whether MY MENU is current (it is opening page p) or page p is the current table or one of
 * its ancestors: while so, a page opened from MY MENU keeps MY MENU as its parent. */
static int page_open_now(unsigned int p)
{
    unsigned int table = *(volatile unsigned int *)menu_node, depth;
    if (table == (unsigned int)&xpp_menu_my_menu_table) return 1;
    for (depth = 0; table && depth < 8; ++depth) {
        if (table == (unsigned int)&xpp_menu_pages[p]) return 1;
        table = ((const struct menu_table *)table)->parent;
    }
    return 0;
}
#endif
/* An alias's visible rows are evaluated in its own context before publishing
 * its opener. The actual key press installs that context for the open page. */
static int refresh_alias_page(const struct xpp_menu_item *opener, unsigned int parent,
                              unsigned int list, unsigned int depth)
{
    /* A page that is its own row opens itself. */
    unsigned int p = (unsigned int)page_index(opener->open_page ? opener->open_page : opener);
    const struct xpp_menu_item *saved_opener = page_openers[p];
    unsigned int saved_context = page_contexts[p];
    int saved_preparing = preparing_page;
#if defined(XPP_MENU_IQ_PAGES) && defined(FM_XT20_STOCK_MENU)
    unsigned int saved_parent = xpp_menu_pages[p].parent, saved_list = page_list[p];
#endif
#ifdef XP4_TARGET
    if (!xpp_menu_context_open(ui_mode, menu_open) && opener != focal_page_opener)
        return page_has_declared_rows(p, depth);
#else
    if (!xpp_menu_context_open(ui_mode, menu_open)) return page_has_declared_rows(p, depth);
#endif
    page_openers[p] = opener;
    page_contexts[p] = opener->context;
    preparing_page = 1;
#ifdef XPP_MENU_IQ_PAGES
    page_list[p] = list;
    xpp_menu_pages[p].parent = parent;
#else
    (void)parent;
    (void)list;
#endif
    refresh_page_tree(p, depth);
    page_openers[p] = saved_opener;
    page_contexts[p] = saved_context;
    preparing_page = saved_preparing;
#if defined(XPP_MENU_IQ_PAGES) && defined(FM_XT20_STOCK_MENU)
    /* A page open from MY MENU keeps MY MENU as its parent (BACK returns there),
     * while its home list's refresh evaluates it in the home context. */
    if (saved_parent == (unsigned int)&xpp_menu_my_menu_table && page_open_now(p)) {
        xpp_menu_pages[p].parent = saved_parent;
        page_list[p] = saved_list;
    }
#endif
    return page_rows_of[p] != 0;
}
/* Native list pages. Child tables retain their actual parent so stock
 * push/pop restores the parent cursor. The declaration validator bounds trees
 * to four page nodes; recursion is bounded defensively as well. */
/* The XPP_MENU_ENTRY row of page p after entry `after` (-1: the first) in (key, name) order, or -1.
 * (XPP_MENU_IQ_PAGES puts an entry a page layout moves first on its page instead.) */
static int next_page_entry(unsigned int p, int after)
{
    int e, next = -1;
    for (e = 0; e < (int)xpp_entries; ++e) {
        if (!entry_published((unsigned int)e) || page_of((unsigned int)e) != (int)p) continue;
        if (after >= 0 && (entry(e)->key < entry(after)->key || (entry(e)->key == entry(after)->key && e <= after)))
            continue;
        if (next < 0 || entry(e)->key < entry(next)->key) next = e;
    }
    return next;
}

static void refresh_page_tree(unsigned int p, unsigned int depth)
{
    unsigned int n = 0, e, q;
    int pe = -1;
#ifdef XPP_MENU_IQ_PAGES
    unsigned int alias_parent;
#endif
    const struct xpp_menu_item *previous_opener = page_opener;
    unsigned int previous_context = page_context;
#ifdef XPP_MENU_IQ_PAGES
    int parent = page_parent[p];
#else
    int parent = pages[p]->parent_item ? page_index(pages[p]->parent_item) : -1;
#endif
    if (depth >= 4) { xpp_menu_status |= STATUS_BAD_ENTRY; return; }
    page_opener = page_openers[p];
    page_context = page_contexts[p];
#ifdef XPP_MENU_IQ_PAGES
    alias_parent = page_opener && page_opener->open_page ? xpp_menu_pages[p].parent : 0;
#endif
    /* During descent, an unopened declared child already has a known opener
     * and context. Its rows may depend on them before its parent adds its row.
     * Standalone pages wait for an actual alias to supply their context. */
    if (!page_opener && preparing_page && (pages[p]->parent || pages[p]->parent_item)) {
        page_opener = pages[p];
        page_context = pages[p]->context;
    }
    if (parent < 0 && !pages[p]->parent && page_opener && page_opener->parent_item)
        parent = page_index(page_opener->parent_item);
    for (q = 0; q < page_count; ++q)
#ifdef XPP_MENU_IQ_PAGES
        if (page_parent[q] == (int)p) {
            page_list[q] = page_list[p];
            refresh_page_tree(q, depth + 1);
        }
#else
        if (pages[q]->parent_item == pages[p]) refresh_page_tree(q, depth + 1);
#endif
    copy_label(labels[page_label(p)], pages[p]->label);
    copy_label(labels[page_title_label(p)],
        page_opener && pages[p]->page->title_text ? pages[p]->page->title_text(pages[p]) :
        (pages[p]->page->title ? pages[p]->page->title : pages[p]->label));
#ifdef XPP_MENU_IQ_PAGES
    /* Entries a page layout moves into this page, and XPP_MENU_ENTRY rows of it, come first. */
    for (e = 0; e < xpp_entries; ++e) {
        if (!entry_published(e) || page_of(e) != (int)p) continue;
        if (n == PAGE_CAPACITY(p)) { xpp_menu_status |= STATUS_TOO_MANY; break; }
        PAGE_ROW_RECORDS(p)[n] = (struct menu_row){entry_item(e), (unsigned int)&xpp_menu_setup_options[e]};
        PAGE_RESOURCE_RECORDS(p)[n] = page_record(p, title_label(e));
        ++n;
    }
#else
    /* XPP_MENU_ENTRY rows of this page (.parent_item) merge with its items and pages by key. */
    pe = next_page_entry(p, -1);
#endif
    for (e = xpp_entries, q = 0; e < entries || q < page_count || pe >= 0;) {
        unsigned int label, key;
        const struct menu_table *child;
        if (pe >= 0 && (e == entries || entry(pe)->key <= key_of(item(e))) &&
            (q == page_count || entry(pe)->key <= pages[q]->key)) {
            key = entry_item((unsigned int)pe);
            child = &xpp_menu_setup_options[pe];
            label = title_label((unsigned int)pe);
            pe = next_page_entry(p, pe);
        } else if (q < page_count && (e == entries || pages[q]->key < key_of(item(e)))) {
            unsigned int sub = q++;
#ifdef XPP_MENU_IQ_PAGES
            if (page_parent[sub] != (int)p || !page_rows_of[sub] || !item_visible(pages[sub])) continue;
#else
            if (pages[sub]->parent_item != pages[p] || !page_rows_of[sub] || !item_visible(pages[sub])) continue;
#endif
            key = PAGE_ITEM + sub;
            child = caption_child(pages[sub], &xpp_menu_pages[sub]);
            label = page_label(sub);
        } else {
            unsigned int row = e++;
            if (page_of(row) != (int)p || !item_visible(item(row))) continue;
            if (menu_mode() && (preparing_page ? show_values(row) : refresh_catalog(row))) continue;
            key = entry_item(row);
            if (item(row)->open_page) {
                unsigned int sub = (unsigned int)page_index(item(row)->open_page);
                if (!refresh_alias_page(item(row), (unsigned int)&xpp_menu_pages[p],
#ifdef XPP_MENU_IQ_PAGES
                                        page_list[p],
#else
                                        0,
#endif
                                        depth + 1)) continue;
                child = caption_child(item(row), &xpp_menu_pages[sub]);
            } else child = &xpp_menu_setup_options[row];
            label = title_label(row);
        }
        if (n == PAGE_CAPACITY(p)) { xpp_menu_status |= STATUS_TOO_MANY; break; }
        PAGE_ROW_RECORDS(p)[n] = (struct menu_row){key, (unsigned int)child};
#ifdef XPP_MENU_IQ_PAGES
        PAGE_RESOURCE_RECORDS(p)[n] = page_record(p, label);
#else
        PAGE_RESOURCE_RECORDS(p)[n] = setup_save_resources[0];
        PAGE_RESOURCE_RECORDS(p)[n].words[0] = TAG | page_title_label(p);
        PAGE_RESOURCE_RECORDS(p)[n].words[PAGE_LABEL_WORD] = TAG | label;
#endif
        ++n;
    }
    PAGE_ROW_RECORDS(p)[n] = (struct menu_row){ROW_END, 0};
    page_rows_of[p] = n;
#if defined(XPP_MENU_IQ_PAGES) && defined(FM_XT20_STOCK_MENU)
    /* A page open from MY MENU keeps MY MENU as its parent through a rebuild. */
    if (xpp_menu_pages[p].parent == (unsigned int)&xpp_menu_my_menu_table && page_open_now(p))
        alias_parent = xpp_menu_pages[p].parent;
#endif
    xpp_menu_pages[p] = XPP_MENU_TABLE(
#ifdef XPP_MENU_IQ_PAGES
        page_menu(p), LIST_PROPERTY, XPP_LIST_ROWS_PER_PAGE,
        alias_parent ? alias_parent : parent >= 0 ? (unsigned int)&xpp_menu_pages[parent] :
        (unsigned int)list_of(page_list[p] ? page_list[p] : XPP_MENU_SETUP_SAVE_DATA)->table,
#else
#ifdef XPP_REC_PAGE_INDEX
        rec_page_index(p), LIST_PROPERTY, XPP_LIST_ROWS_PER_PAGE,
#else
        PAGE_MENU, LIST_PROPERTY, XPP_LIST_ROWS_PER_PAGE,
#endif
        parent >= 0 ? (unsigned int)&xpp_menu_pages[parent] :
        (unsigned int)list_of(pages[p]->parent ? pages[p]->parent->list :
                (page_opener && page_opener->parent ? page_opener->parent->list : XPP_MENU_SETUP_SAVE_DATA))->table,
#endif
        PAGE_ROW_RECORDS(p), PAGE_RESOURCE_RECORDS(p), PAGE_ID + p, XPP_PAGE_KIND, XPP_PAGE_FLAGS);
#ifdef XPP_MENU_IQ_PAGES
    if (preparing_page && page_layout_of[p] && n) layout_page(p);
#endif
    page_opener = previous_opener;
    page_context = previous_context;
}
static void refresh_page(unsigned int p) { refresh_page_tree(p, 0); }

/* Whether page p lists a row now, on the UI task. The tables are built in the boot table walk, before the mods
 * start: a page whose rows come later (HIDE FILMS) had none then and is counted again here. */
static int page_filled(unsigned int p)
{
    if (!page_rows_of[p]) refresh_page(p);
    return page_rows_of[p] != 0;
}

/* Whether page p gets its place in a list. An empty page that declares rows keeps one, so that no other row moves
 * when its rows come; menucom_request hides it until then. */
static int page_placed(unsigned int p) { return page_rows_of[p] || page_has_declared_rows(p, 0); }

#ifdef FM_XT20_STOCK_MENU
void xpp_menu_set_focal_page_opener(const struct xpp_menu_item *opener)
{
    if (opener == focal_page_opener) return;
    focal_page_opener = opener;
    if (opener && opener->open_page) {
        int p = page_index(opener->open_page);
        /* Sibling aliases share the page's generated title, rows and
         * option resources. Stock rebuilds them during its push. Focal
         * parks stock on an ancestor, so rebuild when Focal takes ownership. */
        if (p >= 0)
            refresh_alias_page(opener, xpp_menu_pages[p].parent, page_list[p], 0);
    }
}

/* Focal opens the page behind an item. Stock's push builds the page's rows again, so an item
 * whose visible() answer changed since the last build (hide-films' CARD FILMS, once the SD card's
 * films loaded) has its row. Focal pushes no stock table, so it asks here. Call before the page
 * is drawn: an open page's rows never move under its cursor. */
void xpp_menu_refresh_opened_page(const struct xpp_menu_item *opener)
{
    int p = page_index(opener->open_page ? opener->open_page : opener);
    if (p >= 0) (void)refresh_alias_page(opener, xpp_menu_pages[p].parent, page_list[p], 0);
}
#endif

void xpp_menu_refresh_committed_page(const struct xpp_menu_item *page)
{
    int p = page_index(page);
    /* Focal commits while stock's cursor can still be parked on the tab. */
    if (p >= 0) refresh_page((unsigned int)p);
}

#ifdef XPP_MENU_IQ_PAGES
/* Page layouts (xpp_menu_entries.h, XPP_MENU_LAYOUT_PAGE) reachable from the card's list layouts
 * through .page rows, and the page item each stands for: the layout's .item when that page is on the
 * card, else one made here and titled .title (0: no page). */
static const struct xpp_menu_layout *layout_pages[XPP_MENU_PAGE_LAYOUTS];
static const struct xpp_menu_item *layout_items[XPP_MENU_PAGE_LAYOUTS];
static unsigned int layout_page_count;

static void collect_page_layouts(const struct xpp_menu_layout *layout, unsigned int depth)
{
    unsigned int r, k;
    for (r = 0; depth < 4 && r < layout->count; ++r) {
        const struct xpp_menu_layout *page = layout->rows[r].page;
        if (!page || page->list != XPP_MENU_LAYOUT_PAGE) continue;
        for (k = 0; k < layout_page_count && layout_pages[k] != page; ++k) {}
        if (k < layout_page_count) continue;
        if (layout_page_count == XPP_MENU_PAGE_LAYOUTS) { xpp_menu_status |= STATUS_TOO_MANY; continue; }
        layout_pages[layout_page_count++] = page;
        collect_page_layouts(page, depth + 1);
    }
}

/* A page layout has a row on this card: an item or entry it names is linked (the weak references of a
 * mod that is not on the card are 0), or a sub-page of its has one. A titled layout without one is not
 * synthesized (its slot's placeholder stands in, as a page without rows gets no row anyway), so the X70
 * tree's unported folders cost no page slot. */
static int layout_has_rows(const struct xpp_menu_layout *layout, unsigned int depth)
{
    unsigned int r;
    for (r = 0; depth < 4 && r < layout->count; ++r) {
        const struct xpp_menu_layout_row *row = &layout->rows[r];
        if (row->item || row->entry) return 1;
        if (row->page && row->page->list == XPP_MENU_LAYOUT_PAGE &&
            ((row->page->item && page_index(row->page->item) >= 0) || layout_has_rows(row->page, depth + 1)))
            return 1;
    }
    return 0;
}

/* Library memory only: a synthetic page has no parent of its own; the layout row naming it places it. */
static void synthesize_pages(void)
{
    unsigned int i, l, s;
    if (!xpp_menu_layouts || !&xpp_menu_layout_count) return;
    for (l = 0; l < xpp_menu_layout_count; ++l)
        if (xpp_menu_layouts[l].list >= 1 && xpp_menu_layouts[l].list <= ENGINE_LISTS)
            collect_page_layouts(&xpp_menu_layouts[l], 0);
    for (i = 0; i < layout_page_count; ++i) {
        const struct xpp_menu_layout *layout = layout_pages[i];
        layout_items[i] = 0;
        if (layout->item && page_index(layout->item) >= 0) { layout_items[i] = layout->item; continue; }
        if (!layout->title || !layout_has_rows(layout, 0)) continue;
        if (page_count == XPP_MENU_PAGES) { xpp_menu_status |= STATUS_TOO_MANY; continue; }
        s = page_count;
        synthetic_titles[s].title = layout->title->text;
        synthetic_pages[s] = (struct xpp_menu_item){
            .key = 0x7fff0000 + (int)i, .label = layout->title->text, .page = &synthetic_titles[s] };
        layout_items[i] = pages[page_count++] = &synthetic_pages[s];
    }
}

static int layout_page_index(const struct xpp_menu_layout *layout)
{
    unsigned int i;
    for (i = 0; i < layout_page_count; ++i)
        if (layout_pages[i] == layout) return layout_items[i] ? page_index(layout_items[i]) : -1;
    return -1;
}

/* A layout's .page rows, and its .item rows that name a page, put that page on the layout's list
 * (parent -1) or page (parent >= 0). */
static void place_layout_rows(const struct xpp_menu_layout *layout, int parent, unsigned int list)
{
    unsigned int r;
    int q;
    for (r = 0; r < layout->count; ++r) {
        const struct xpp_menu_layout_row *row = &layout->rows[r];
        q = row->page ? layout_page_index(row->page) : row->item && row->item->page ? page_index(row->item) : -1;
        if (q < 0 || q == parent) continue;
        page_parent[q] = parent;
        if (parent < 0) page_list[q] = list;
    }
}

/* Each page's parent (its declaration's, unless a layout places it) and the list its tree opens from.
 * A chain that does not end at a list within 4 steps (also a cycle) leaves the page on no list. */
static void place_pages(void)
{
    unsigned int p, l, i, depth;
    int q;
    for (p = 0; p < page_count; ++p) {
        q = pages[p]->parent_item ? page_index(pages[p]->parent_item) : -2;
        page_parent[p] = pages[p]->parent ? -1 : q < 0 ? -2 : q;
        page_list[p] = pages[p]->parent ? pages[p]->parent->list : 0;
        page_layout_of[p] = 0;
    }
    for (i = 0; i < layout_page_count; ++i)
        if ((q = layout_page_index(layout_pages[i])) >= 0) page_layout_of[q] = layout_pages[i];
    if (xpp_menu_layouts && &xpp_menu_layout_count)
        for (l = 0; l < xpp_menu_layout_count; ++l)
            if (xpp_menu_layouts[l].list >= 1 && xpp_menu_layouts[l].list <= ENGINE_LISTS)
                place_layout_rows(&xpp_menu_layouts[l], -1, xpp_menu_layouts[l].list);
    for (p = 0; p < page_count; ++p)
        if (page_layout_of[p]) place_layout_rows(page_layout_of[p], (int)p, 0);
    for (p = 0; p < page_count; ++p) {
        for (q = (int)p, depth = 0; depth < 4 && page_parent[q] >= 0; ++depth) q = page_parent[q];
        page_list[p] = page_parent[q] == -1 && list_of(page_list[q]) ? page_list[q] : 0;
    }
}

/* Entries and items a page layout names are rows of that page (their own list loses the row). */
static void move_entries(void)
{
    unsigned int p, r, e;
    for (p = 0; p < page_count; ++p) {
        const struct xpp_menu_layout *layout = page_layout_of[p];
        for (r = 0; layout && r < layout->count; ++r)
            for (e = 0; e < entries; ++e)
                if (is_item(e) ? layout->rows[r].item == item(e) : layout->rows[r].entry == entry(e))
                    moved_to[e] = (unsigned char)(p + 1);
    }
}

#ifdef FM_XT20_STOCK_MENU
static int allocate_page_records(void)
{
    unsigned int offset = 0;
    unsigned int p, e;
    for (p = 0; p < page_count; ++p) page_capacity[p] = 0;
    for (e = 0; e < entries; ++e) {
        int parent = page_of(e);
        if (parent >= 0) ++page_capacity[parent];
    }
    for (p = 0; p < page_count; ++p)
        if (page_parent[p] >= 0) ++page_capacity[page_parent[p]];
    for (p = 0; p < page_count; ++p) {
        const struct xpp_menu_layout *layout = page_layout_of[p];
        unsigned int r, count = page_capacity[p], extra = 0;
        for (r = 0; layout && r < layout->count; ++r)
            if (layout->rows[r].placeholder) ++extra;
        /* Each layout can request all of its placeholders, independently of
         * visibility. The shared placeholder registry enforces the global cap,
         * but slices must stay independent of which page opens first. */
        if (extra > XPP_MENU_PLACEHOLDERS) extra = XPP_MENU_PLACEHOLDERS;
        count += extra;
        page_capacity[p] = count < PAGE_ROWS ? count : PAGE_ROWS;
        page_offset[p] = offset;
        offset += page_capacity[p];
    }
    return offset <= PAGE_RESOURCE_POOL;
}
#endif

/* Build root trees and standalone alias targets through the same bounded page
 * renderer used on descent. Layout policy supplies ownership/order; declarations
 * retain visibility, context, title callbacks and open_page semantics. */
__attribute__((noinline)) static void build_pages(void)
{
    unsigned int p;
    for (p = 0; p < page_count; ++p)
        if (page_parent[p] < 0) refresh_page(p);
    for (p = 0; p < page_count; ++p)
        if (page_layout_of[p] && page_rows_of[p]) layout_page(p);
}
#ifdef XPP_MENU_ROW_VISIBLE
extern volatile unsigned char menu_open;
volatile unsigned int xpp_menu_page_refreshes;   /* tests */
int xpp_menu_pages_refresh(void)
{
    unsigned int e;
    if (!ready || refused || menu_open) return -1;
#ifdef XPP_MENU_LABEL_TEXT
    for (e = xpp_entries; e < entries; ++e)
        if (item(e)->parent_item && item(e)->label_text) copy_title(e, item(e)->label_text(item(e)));
#else
    (void)e;
#endif
    build_pages();
    ++xpp_menu_page_refreshes;
    return 0;
}
#endif
#endif

static void index_stock_values(void)
{
    struct stock_value_list pending[ENGINE_LISTS] = {0};
    unsigned int e = entries, count = 0, i;

    /* Build deterministic links before publishing the heads. Another caller
     * preparing the same declarations produces the same links. */
    while (e > xpp_entries) {
        const struct xpp_menu_stock_list *list;
        unsigned int table;
        --e;
        list = list_of(setup_of(e));
        if (!list) continue;
        table = (unsigned int)list->table;
        for (i = 0; i < count && pending[i].table != table; ++i) {}
        if (i == count) {
            pending[i].table = table;
            ++count;
        }
        stock_value_next[e] = pending[i].first;
        pending[i].first = e + 1;
    }
    for (i = 0; i < count; ++i) stock_value_lists[i] = pending[i];
    stock_value_list_count = count;
}

/* One engine list's rows: its entries (name order), then its items and pages by key,
 * hiding items whose visible() is false. Runs at prepare and again from
 * xpp_menu_list_refresh when an item's visibility changed. */
/* The stock row list l shows at each position (xpp_menu_stock_order): 1 when order holds a
 * permutation of the list's stock rows, 0 for the firmware's own order. */
enum { STOCK_ORDER_ROWS = 64 };
static int stock_order(unsigned int l, const struct xpp_menu_stock_list *list, unsigned char *order)
{
    unsigned char seen[STOCK_ORDER_ROWS];
    unsigned int i, n = list->stock_rows;
    if (!xpp_menu_stock_order || n > STOCK_ORDER_ROWS || !xpp_menu_stock_order(l, list->stock_row_source, n, order))
        return 0;
    for (i = 0; i < n; ++i) seen[i] = 0;
    for (i = 0; i < n; ++i) {
        if (order[i] >= n || seen[order[i]]) return 0;
        seen[order[i]] = 1;
    }
    return 1;
}

static void build_list_rows(unsigned int l)
{
    const struct xpp_menu_stock_list *list = list_of(l);
    unsigned int setup = 0, e, p, i;
    unsigned char order[STOCK_ORDER_ROWS];
    int ordered;
    if (!list) return;
    ordered = stock_order(l, list, order);
    for (i = 0; i < list->stock_rows; ++i) {
        list->rows[i] = list->stock_row_source[ordered ? order[i] : i];
        list->resources[i] = list->stock_resources[ordered ? order[i] : i];
    }
    for (e = 0; e < xpp_entries; ++e) {
        if (setup_of(e) != rows_list(l)) continue;
        if (setup < list_room(l))
            append_row(list, &setup, entry_item(e), &xpp_menu_setup_options[e], title_label(e));
        else xpp_menu_status |= STATUS_TOO_MANY;
    }
    for (e = xpp_entries, p = 0; e < entries || p < page_count;) {
        if (p < page_count && (e == entries || pages[p]->key < key_of(item(e)))) {
#ifdef XPP_MENU_IQ_PAGES
            int on_list = page_placed(p) && page_parent[p] == -1 && page_list[p] == l &&
                item_visible(pages[p]);
#else
            int on_list = page_placed(p) && pages[p]->parent && pages[p]->parent->list == l &&
                item_visible(pages[p]);
#endif
            if (on_list && setup < list_room(l))
                append_row(list, &setup, PAGE_ITEM + p, caption_child(pages[p], &xpp_menu_pages[p]), page_label(p));
            else if (on_list) xpp_menu_status |= STATUS_TOO_MANY;
            ++p;
        } else {
            if (setup_of(e) == rows_list(l) && item_visible(item(e)) &&
                (!item(e)->open_page || refresh_alias_page(item(e), (unsigned int)list->table, l, 0))) {
                if (setup < list_room(l))
                    append_row(list, &setup, entry_item(e),
                        item(e)->open_page ? caption_child(item(e), &xpp_menu_pages[page_index(item(e)->open_page)])
                                           : &xpp_menu_setup_options[e],
                        title_label(e));
                else xpp_menu_status |= STATUS_TOO_MANY;
            }
            ++e;
        }
    }
    list->rows[list->stock_rows + setup] = (struct menu_row){ROW_END, 0};
}

/* Labels, the entries' tables and their rows in the value lists. Writes only
 * library memory and calls the entries' format. */
#if defined(XP4_TARGET) || defined(FM_XT20_BULK_REGION)
/* lib/bulk-zero (targets with a bulk region): the tables below live in bulk storage, and stock reaches the
 * menu hooks before the settings start hook, so clear it before the first table is built. */
extern void xpp_bulk_zero(void) __attribute__((weak));
#endif

#ifdef XP4_TARGET
static void copy_stock_rows(struct menu_row *rows, const struct menu_row *stock, unsigned int count)
{
    unsigned int i;
    for (i = 0; i < count; ++i) rows[i] = stock[i];
    rows[count] = (struct menu_row){ROW_END, 0};
}

/* The stock rows of every list this library repoints (see STOCK_ROWS), from the firmware's tables. */
static void fill_stock_rows(void)
{
    copy_stock_rows(xpp_menu_entries_func_rows, setup_func_set_rows, FUNC_STOCK_ROWS);
    copy_stock_rows(xpp_menu_entries_quick_rows, quick_menu_item_rows, QUICK_STOCK_ROWS);
    copy_stock_rows(xpp_menu_entries_selectable_rows, quick_selectable_rows, SELECTABLE_STOCK_ROWS);
    copy_stock_rows(xpp_menu_entries_setup_rows, setup_save_rows, SETUP_SAVE_STOCK_ROWS);
    copy_stock_rows(xpp_menu_entries_image_rows, recmenu_image_rows, IMAGE_STOCK_ROWS);
    copy_stock_rows(xpp_menu_entries_setup_root_rows, setup_rows, SETUP_ROOT_STOCK_ROWS);
}
#endif

#ifdef XPP_MENU_RESET
static void note_defaults(void);
#endif
static void prepare(void)
{
    unsigned int e, c, v, i, j, l, p, total, fn_assignable = 0, q_assignable = 0;
    unsigned int declared = (unsigned int)(__xpp_menu_entries_end - __xpp_menu_entries_start);
    unsigned int count;
    if (ready) return;
#if defined(XP4_TARGET) || defined(FM_XT20_BULK_REGION)
    if (xpp_bulk_zero)
        xpp_bulk_zero();
#endif
#ifdef XP4_TARGET
    fill_stock_rows();
#endif
    for (i = 0; i < FUNC_STOCK_ROWS + XPP_MENU_ENTRIES; ++i) {
        fn_entry_by_row[i] = 0;
        fn_stock_row_by_row[i] = i < FUNC_STOCK_ROWS ? i + 1 : 0;
    }
    if (declared > XPP_MENU_ENTRIES) { xpp_menu_status |= STATUS_TOO_MANY; declared = XPP_MENU_ENTRIES; }
    for (e = 0; e < declared; ++e) {
        const struct xpp_menu_entry *entry_declaration = entry(e);
        if (!entry_declaration->count || entry_declaration->count > XPP_MENU_VALUES ||
            !entry_declaration->get || !entry_declaration->set ||
            (!!entry_declaration->checkpoint != !!entry_declaration->restore) ||
            !entry_declaration->title || (!entry_declaration->values && !entry_declaration->format) ||
            (entry_declaration->setup_list && !list_of(entry_declaration->setup_list))) {
            xpp_menu_status |= STATUS_BAD_ENTRY;
            break;
        }
    }
    xpp_entries = e;
    total = (unsigned int)(__x70_menu_items_end - __x70_menu_items_start);
    for (count = 0, e = 0; e < total; ++e) {
        const struct xpp_menu_item *declared_item = &__x70_menu_items_start[e];
        if (declared_item->optional_parent && !declared_item->parent && !declared_item->parent_item)
            continue;
#ifdef XPP_MENU_IQ_PAGES
        if (declared_item->page) {          /* every page is a real page, also on the I.Q. list */
            if (page_count == XPP_MENU_PAGES) xpp_menu_status |= STATUS_TOO_MANY;
            else pages[page_count++] = declared_item;
            continue;
        }
#endif
        if (declared_item->page && declared_item->parent && flat_list(declared_item->parent->list)) {
            if (!declared_item->label || declared_item->parent_item || declared_item->value ||
                declared_item->choices || declared_item->dynamic_choices) xpp_menu_status |= STATUS_BAD_ENTRY;
            else if (flat_count == XPP_MENU_PAGES) xpp_menu_status |= STATUS_TOO_MANY;
            else flats[flat_count++] = declared_item;
#ifdef XPP_MENU_NESTED_FLAT
        /* Target-header switch (off by default): a page whose parent item is a flat page of the
         * I.Q. list (lib/shape-state's SHAPE & ASPECT on lib/fujimod-page's FUJIMOD) is flat too:
         * its rows are rows of the I.Q. list at the outer page's key. Without it such a page
         * fails the page check below, which also drops every later page. */
        } else if (declared_item->page && declared_item->parent_item && !declared_item->parent &&
                   declared_item->parent_item->page && declared_item->parent_item->parent &&
                   flat_list(declared_item->parent_item->parent->list)) {
            if (!declared_item->label || declared_item->value ||
                declared_item->choices || declared_item->dynamic_choices) xpp_menu_status |= STATUS_BAD_ENTRY;
            else if (flat_count == XPP_MENU_PAGES) xpp_menu_status |= STATUS_TOO_MANY;
            else flats[flat_count++] = declared_item;
#endif
        } else if (declared_item->page) {
            if (page_count == XPP_MENU_PAGES) xpp_menu_status |= STATUS_TOO_MANY;
            else pages[page_count++] = declared_item;
#ifdef XPP_MENU_DYNAMIC
        } else if (dyn_claims(declared_item)) {
            ++xpp_menu_dynamic_items;       /* a dynamic page's row: no entry, no Fn/Q or list row */
#endif
        } else if (xpp_entries + count == XPP_MENU_ENTRIES) {
            xpp_menu_status |= STATUS_TOO_MANY;
        } else {
            items[count++] = declared_item;
        }
    }
    for (i = 1; i < count; ++i) {           /* the item's key order, as on X70 */
        const struct xpp_menu_item *moving = items[i];
        for (j = i; j > 0 && key_after(items[j - 1], moving); --j) items[j] = items[j - 1];
        items[j] = moving;
    }
#ifdef XPP_MENU_IQ_PAGES
    synthesize_pages();
#endif
    for (i = 1; i < page_count; ++i) {
        const struct xpp_menu_item *moving = pages[i];
        for (j = i; j > 0 && pages[j - 1]->key > moving->key; --j) pages[j] = pages[j - 1];
        pages[j] = moving;
    }
#ifdef XPP_MENU_IQ_PAGES
    place_pages();
    for (p = 0; p < page_count; ++p)        /* a page: a label and no values */
        if (!pages[p]->label || pages[p]->value || pages[p]->choices || pages[p]->dynamic_choices) {
            xpp_menu_status |= STATUS_BAD_ENTRY;
            page_list[p] = 0;               /* gets no row; its rows are on no list */
        }
#else
    for (p = 0; p < page_count; ++p) {      /* a page: a label, a page list parent, no values */
        const struct xpp_menu_item *page = pages[p];
        if (!page->label || (page->parent && page->parent_item) ||
            (page->parent_item && page_index(page->parent_item) < 0) ||
            (page->parent && (flat_list(page->parent->list) || !list_of(page->parent->list))) ||
            (page->setup_after_key && !page->parent) ||
            page->value || page->choices || page->dynamic_choices) {
            xpp_menu_status |= STATUS_BAD_ENTRY;
            break;
        }
    }
    page_count = p;
#endif
    for (i = 0; i < xpp_entries; ++i)       /* an entry on a page: a declared page, no list placement */
        if (entry(i)->parent_item && (page_index(entry(i)->parent_item) < 0 || entry(i)->setup_list ||
                                      entry(i)->setup_after_key)) {
            xpp_menu_status |= STATUS_BAD_ENTRY;
            break;
        }
    for (e = 0; e < count; ++e) {           /* a row: either a stock list parent or a page */
        item_counts[e] = choices_count(items[e]);
#ifdef XPP_MENU_FN_ACTION
        if (items[e]->label && fn_only(items[e])) continue;     /* Fn-only: no list, no page, no values */
#endif
        if (!items[e]->label ||
            (items[e]->fn_after_key && !fn_action_item(items[e])) ||
            (items[e]->fn_action_identity && !fn_action_item(items[e])) ||
            (!action_row(items[e]) && !fn_action_item(items[e]) && !items[e]->heading && !items[e]->open_page &&
             item_visible(items[e]) && (!item_counts[e] || (!items[e]->value && !items[e]->dynamic_choices))) ||
            (items[e]->open_page && (page_index(items[e]->open_page) < 0 || item_counts[e])) ||
            (items[e]->heading && (item_counts[e] || items[e]->activate || items[e]->open_page)) ||
            (items[e]->choice_values && (items[e]->choice_values == items[e] ||
             items[e]->choice_values->choice_values ||
             items[e]->choice_values->dynamic_choices != items[e]->dynamic_choices ||
             items[e]->choice_values->choices != items[e]->choices ||
             items[e]->choice_values->choice_resource_fn != items[e]->choice_resource_fn)) ||
            (items[e]->parent && items[e]->parent_item) ||
            (items[e]->setup_after_key && (!items[e]->parent || items[e]->parent_item)) ||
            /* Standalone and Fn actions are enrolled by binding providers
             * rather than displayed as menu rows. Value catalogs still need a
             * parent. */
            (!items[e]->parent && !items[e]->parent_item &&
             !action_row(items[e]) && !fn_action_item(items[e])) ||
            (items[e]->parent && !list_of(items[e]->parent->list)) ||
            (items[e]->parent_item && page_index(items[e]->parent_item) < 0 && !flat_of(items[e]))) {
            xpp_menu_status |= STATUS_BAD_ENTRY;
            break;
        }
        if (items[e]->fn_action_identity)
            for (j = 0; j < e; ++j)
                if (items[j]->fn_action_identity == items[e]->fn_action_identity) {
                    xpp_menu_status |= STATUS_BAD_ENTRY;
                    break;
                }
        if (xpp_menu_status) break;
        if (items[e]->fn_after_key) {
            unsigned int anchor = items[e]->fn_after_key - 1;
            for (i = 0; i < FUNC_STOCK_ROWS && xpp_menu_entries_func_rows[i].key != anchor; ++i) {}
            if (i == FUNC_STOCK_ROWS) { xpp_menu_status |= STATUS_BAD_ENTRY; break; }
        }
    }
    item_entries = e;
    if (xpp_menu_status) { refuse_menu(); return; }
    entries = xpp_entries + item_entries;
    for (i = 0, e = 0; e < entries; ++e) {   /* the value pool, in entry order; a shared list once, at its largest */
        const struct xpp_menu_item *list = values_list(e);
        unsigned int reserve = reserve_of(e);
        for (c = 0; c < e && (!list || values_list(c) != list); ++c) {}
        catalog_of[e] = (unsigned char)c;
        if (c < e) {
            value_base[e] = value_base[c];
            continue;
        }
        for (j = e + 1; list && j < entries; ++j)
            if (values_list(j) == list && reserve_of(j) > reserve) reserve = reserve_of(j);
        if (i + reserve > VALUE_POOL) {
            xpp_menu_status |= STATUS_TOO_MANY;
            if (e < xpp_entries) xpp_entries = e;
            item_entries = e - xpp_entries;
            entries = e;
            break;
        }
        value_base[e] = (unsigned short)i;
        for (v = 0; v < reserve; ++v) value_entry[i + v] = (unsigned char)e;
        i += reserve;
    }
    if (xpp_menu_status) { refuse_menu(); return; }
    for (p = 0; p < page_count; ++p) {
        page_caption_slots[p] = 0;
        if (!pages[p]->value_resource_fn) continue;
        if (i == VALUE_POOL) { xpp_menu_status |= STATUS_TOO_MANY; break; }
        page_caption_slots[p] = (unsigned short)(1 + i++);
    }
    if (xpp_menu_status) { refuse_menu(); return; }
    xpp_menu_values_used = i;
#ifdef XPP_MENU_IQ_PAGES
    move_entries();
#if defined(FM_XT20_STOCK_MENU)
    if (!allocate_page_records()) {
        xpp_menu_status |= STATUS_TOO_MANY;
        refuse_menu();
        return;
    }
#endif
#endif
    for (i = 0; i < FUNC_STOCK_ROWS + XPP_MENU_ENTRIES; ++i) {
        fn_entry_by_row[i] = 0;
        fn_stock_row_by_row[i] = i < FUNC_STOCK_ROWS ? i + 1 : 0;
    }
    unsigned int assigned_keys = 0;
    for (e = 0; e < entries; ++e) {
        refresh_entry(e);
        const int fn_ok = fn_assignable_entry(e);
        const int q_ok = assignable_entry(e, XPP_MENU_EXCLUDE_Q);
        if ((fn_ok || q_ok) && assigned_keys == ASSIGNABLE_MAX) {   /* the next value is a stock one */
            xpp_menu_status |= STATUS_TOO_MANY;
            refuse_menu();
            return;
        }
        entry_assigned_key[e] = (fn_ok || q_ok) ? (unsigned char)(ENTRY_KEY - assigned_keys++) : 0;
        if (fn_ok) {
            if (insert_fn_row(e, &fn_assignable)) xpp_menu_status |= STATUS_BAD_ENTRY;
        }
        if (!q_ok) continue;
        xpp_menu_entries_quick_rows[QUICK_STOCK_ROWS + q_assignable].key = entry_key(e);
        xpp_menu_entries_selectable_rows[SELECTABLE_STOCK_ROWS + q_assignable] = (struct menu_row){ entry_item(e), (unsigned int)&xpp_menu_quick[e] };
        ++q_assignable;
    }
    xpp_menu_entries_func_rows[FUNC_STOCK_ROWS + fn_assignable] = (struct menu_row){ROW_END, 0};
    xpp_menu_entries_quick_rows[QUICK_STOCK_ROWS + q_assignable] = (struct menu_row){ROW_END, 0};
    xpp_menu_entries_selectable_rows[SELECTABLE_STOCK_ROWS + q_assignable] = (struct menu_row){ROW_END, 0};
#ifdef XPP_MENU_IQ_PAGES
    build_pages();
#else
    for (p = 0; p < page_count; ++p) refresh_page(p);
#endif
#ifdef XPP_MENU_DYNAMIC
    dyn_prepare();
#endif
    /* A list's rows: its entries (name order), then its items and pages by key. */
    for (l = 1; l <= ENGINE_LISTS; ++l) build_list_rows(l);
    const struct xpp_menu_stock_list *list = custom_save_list();
    if (list) {
        unsigned int setup = 0;
        for (e = 0; e < xpp_entries; ++e)
            if (custom_save_after_key_of(e)) {
                if (setup < XPP_MENU_ENTRIES)
                    append_row(list, &setup, entry_item(e), &xpp_menu_custom_save_options[e], title_label(e));
                else xpp_menu_status |= STATUS_TOO_MANY;
            }
        list->rows[list->stock_rows + setup] = (struct menu_row){ROW_END, 0};
    }
    if (xpp_menu_status) { refuse_menu(); return; }
    restore_pending_fn_assignments();
    if (xpp_menu_status) { refuse_menu(); return; }
    index_stock_values();
#ifdef XPP_MENU_RESET
    note_defaults();
#endif
    ready = 1;
}

#ifdef XPP_MENU_RESET
/* Stock's resets (README "Stock's menu resets"): a row goes back to the value it had before any card was read, by its
 * own set, as the same value chosen in the list. STILL MENU RESET takes every row in a tab of the still menu, SET-UP
 * RESET the rows that ask for it. */
enum { NO_DEFAULT = 0xff };
static unsigned char default_of[XPP_MENU_ENTRIES] XPP_MENU_TABLES_LATE(menu_defaults);

/* The boot table walk's first lookup comes before lib/settings reads the card, so a value is still the mod's own. A
 * catalog without a current row (recipes) has no default: a row of it is a deed, not a setting. */
static void note_defaults(void)
{
    unsigned int e;
    for (e = 0; e < entries; ++e) {
        const struct xpp_menu_choices *catalog = is_item(e) ? item(e)->dynamic_choices : 0;
        default_of[e] = !count_of(e) || (catalog && (!catalog->current || catalog->current(item(e)) < 0)) ?
            NO_DEFAULT : (unsigned char)get_of(e);
    }
}

/* AF/MF and FLASH SETTING are no lists of the engine on a body without XPP_MENU_AFMF: no row stands there, and a value
 * of a mod's own on one of stock's settings there is not known as one of these menus' (xpp_menu_still_setting). */
static const unsigned char still_lists[] = { XPP_MENU_SETUP_IMAGE, XPP_MENU_SETUP_AFMF, XPP_MENU_SETUP_SHOOTING };

/* The tab entry e's row is in, through the pages it is on. */
static int in_still_menu(unsigned int e)
{
    const struct xpp_menu_item *owned = is_item(e) ? item(e) : entry(e)->parent_item;
    unsigned int list, i;
    while (owned && owned->parent_item) owned = owned->parent_item;
    if (owned) list = owned->parent ? owned->parent->list : 0;
    else list = entry(e)->setup_list;
    for (i = 0; i < sizeof still_lists; ++i)
        if (list == still_lists[i]) return 1;
    return 0;
}

static int in_set_up_reset(unsigned int e)
{
    const struct xpp_menu_item *owned = is_item(e) ? item(e) : entry(e)->parent_item;
    while (owned && !owned->set_up_reset) owned = owned->parent_item;
    return owned != 0;
}

static void rows_reset(int (*taken)(unsigned int e))
{
    unsigned int e;
    if (!ready || refused) return;
    for (e = 0; e < entries; ++e)
        if (default_of[e] != NO_DEFAULT && taken(e)) set_of(e, default_of[e]);
}

void xpp_menu_still_rows_reset(void) { rows_reset(in_still_menu); }
void xpp_menu_set_up_rows_reset(void) { rows_reset(in_set_up_reset); }

int xpp_menu_still_setting(unsigned int property)
{
    unsigned int l, i;
    for (l = 0; l < sizeof still_lists; ++l) {
        const struct xpp_menu_stock_list *list = list_of(still_lists[l]);
        for (i = 0; list && i < list->stock_rows; ++i) {
            const struct menu_table *child = (const struct menu_table *)list->stock_row_source[i].child;
            if (child && child->property == property) return 1;
        }
    }
    return 0;
}
#endif

static int same_text(const char *a, const char *b);

#if defined(FM_XT20_STOCK_MENU) || defined(FM_XPP_NATIVE_FOCAL_MENU)
static const char *registered_item_identity(const struct xpp_menu_item *owned)
{
    const struct xpp_menu_setting *record;
    for (record = __x70_menu_settings_start; record < __x70_menu_settings_end; ++record)
        if (record->item == owned) return record->name;
    return 0;
}

#ifdef FM_XPP_NATIVE_FOCAL_MENU
const char *xpp_menu_row_identity(unsigned int key)
{
    if (key >= ENTRY_ITEM && key - ENTRY_ITEM < entries) {
        const unsigned int e = key - ENTRY_ITEM;
        return e < xpp_entries ? entry(e)->identity : registered_item_identity(item(e));
    }
    if (key >= PAGE_ITEM && key - PAGE_ITEM < page_count)
        return registered_item_identity(pages[key - PAGE_ITEM]);
    return 0;
}
#endif
#endif

#ifdef FM_XT20_STOCK_MENU
/* The declarations are read in place, so an option answers before the menu is prepared. */
int xpp_menu_option_declared(const char *identity, struct xpp_menu_option *option)
{
    const struct xpp_menu_setting *record;
    unsigned int e;
    *option = (struct xpp_menu_option){0};
    for (e = 0; &__xpp_menu_entries_start[e] < __xpp_menu_entries_end; ++e)
        if (entry(e)->identity && same_text(entry(e)->identity, identity)) {
            option->entry = entry(e);
            return 1;
        }
    for (record = __x70_menu_settings_start; record < __x70_menu_settings_end; ++record)
        if (record->name && same_text(record->name, identity)) {
            option->item = record->item;
            return 1;
        }
    return 0;
}

int xpp_menu_option_visible(const struct xpp_menu_option *option)
{
    if (option->item) return item_visible(option->item);
    return option->entry && !option->entry->hidden_by_provider && !xpp_menu_entry_hidden(option->entry);
}

unsigned int xpp_menu_option_count(const struct xpp_menu_option *option)
{
    if (option->item) return choices_count(option->item);
    if (!option->entry) return 0;
#ifdef XPP_MENU_RELABEL
    if (entry_shown[option->entry - __xpp_menu_entries_start])
        return entry_shown[option->entry - __xpp_menu_entries_start] - 1u;
#endif
    return option->entry->count;
}

int xpp_menu_option_current(const struct xpp_menu_option *option)
{
    const unsigned int count = xpp_menu_option_count(option);
    unsigned int index;
    if (option->entry) {
        index = option->entry->get();
        return index < count ? (int)index : -1;
    }
    if (!option->item) return -1;
    if (option->item->dynamic_choices) {
        const int current = option->item->dynamic_choices->current ?
            option->item->dynamic_choices->current(option->item) : -1;
        return current >= 0 && (unsigned int)current < count ? current : -1;
    }
    for (index = 0; index < count; ++index)
        if (choice(option->item, index)->value == *option->item->value) return (int)index;
    return -1;
}

void xpp_menu_option_label(const struct xpp_menu_option *option, unsigned int index, char *out, unsigned int capacity)
{
    char formatted[XPP_MENU_LABEL] = "";
    const char *text = formatted;
    unsigned int at = 0;
    if (!capacity) return;
    if (index < xpp_menu_option_count(option)) {
        if (option->item) text = option->item->dynamic_choices ?
            option->item->dynamic_choices->label(option->item, index) : option->item->choice_labels[index];
        else if (option->entry->values) text = option->entry->values[index];
        else option->entry->format(index, formatted);
    }
    for (; text && text[at] && at + 1u < capacity; ++at) out[at] = text[at];
    out[at] = 0;
}

void xpp_menu_option_set(const struct xpp_menu_option *option, unsigned int index)
{
    const unsigned int count = xpp_menu_option_count(option);
    if (index >= count) return;
    if (option->item) item_set(option->item, count, index);
    else option->entry->set(index);
}

static int registered_identity_present(const struct xpp_menu_registered_row *rows,
                                       unsigned int count, const char *identity)
{
    unsigned int i;
    if (!identity) return 0;
    for (i = 0; i < count; ++i)
        if (rows[i].identity && same_text(rows[i].identity, identity)) return 1;
    return 0;
}

static int registered_row_for_entry(unsigned int e, struct xpp_menu_registered_row *row)
{
    const struct xpp_menu_item *owned = 0;
    const struct menu_table *child;
    unsigned int list, key, label;
    int page, is_page = 0;
    if (e >= entries || !entry_published(e)) return 0;
    page = page_of(e);
    if (!is_item(e)) {
        list = setup_of(e);
        if (!list || !entry(e)->identity) return 0;
        key = entry_item(e);
        label = title_label(e);
        child = &xpp_menu_setup_options[e];
    } else {
        owned = item(e);
        if (owned->heading || !item_visible(owned)) return 0;
        list = page >= 0 ? page_list[page] : setup_of(e);
        if (!list) return 0;
        key = entry_item(e);
        label = title_label(e);
        child = &xpp_menu_setup_options[e];
        if (owned->open_page) {
            int sub = page_index(owned->open_page);
            if (sub < 0 || !list_of(list) ||
                !refresh_alias_page(owned, (unsigned int)list_of(list)->table, list, 0)) return 0;
            child = caption_child(owned, &xpp_menu_pages[sub]);
            is_page = 1;
        }
    }
    if (list == XPP_MENU_SETUP_RAW_CONVERSION) return 0;
    if (row) {
        row->identity = is_item(e) ? registered_item_identity(owned) : entry(e)->identity;
        if (!row->identity) return 0;
        row->home_list = list;
        row->key = key;
        row->label_word = TAG | label;
        row->child = child;
        row->page = (unsigned int)is_page;
    }
    return 1;
}

int xpp_menu_registered_rows(struct xpp_menu_registered_row *rows, unsigned int capacity)
{
    unsigned int e, p, count = 0;
    struct xpp_menu_registered_row candidate;
    if (!rows || !ready || refused) return 0;
    for (e = 0; e < entries; ++e)
        if (registered_row_for_entry(e, &candidate)) {
            if (registered_identity_present(rows, count, candidate.identity)) continue;
            if (count == capacity) return -1;
            rows[count++] = candidate;
        }
    for (p = 0; p < page_count; ++p) {
        if (!page_filled(p) || page_parent[p] < -1 || !item_visible(pages[p])) continue;
        candidate.identity = registered_item_identity(pages[p]);
        if (!candidate.identity) continue;
        candidate.home_list = page_list[p];
        candidate.key = PAGE_ITEM + p;
        candidate.label_word = TAG | page_label(p);
        candidate.child = caption_child(pages[p], &xpp_menu_pages[p]);
        candidate.page = 1;
        if (registered_identity_present(rows, count, candidate.identity)) continue;
        if (count == capacity) return -1;
        rows[count++] = candidate;
    }
    return (int)count;
}

const struct menu_resource *xpp_menu_registered_row_resource(unsigned int home_list, unsigned int key)
{
    const struct xpp_menu_stock_list *list = list_of(home_list);
    unsigned int i;
    if (!ready || refused || !list || !list->rows || !list->resources) return 0;
    for (i = 0; i < 256 && !(list->rows[i].key == ROW_END && !list->rows[i].child); ++i)
        if (list->rows[i].key == key) return &list->resources[i];
    return 0;
}
#endif

static unsigned int setup_after_key_of(unsigned int e)
{
    return is_item(e) ? item(e)->setup_after_key : entry(e)->setup_after_key;
}

/* Moves each entry, item and page list row that names a setup_after_key, with its resource record,
 * to just after that stock row and the rows already placed there (entries in name order, then items
 * and pages by key). Runs once, after the stock records are copied; the rows are found by key, so
 * stock routing and cursor_item() are unaffected. The first row stays stock: the boot table walk
 * reads it. */
/* The row `key` of `list`, moved to just after the stock row `after_key` names and the `before` rows already placed
 * there. */
static void place_row(const struct xpp_menu_stock_list *list, unsigned int key, unsigned int after_key,
                      unsigned int before)
{
    struct menu_row moved_row;
    struct menu_resource moved_resource;
    unsigned int row, insert, anchor = after_key - 1;
    for (row = 0; list->rows[row].key != ROW_END && list->rows[row].key != key; ++row) {}
    for (insert = 0; insert < row && list->rows[insert].key != anchor; ++insert) {}
    if (list->rows[row].key == ROW_END || insert == row) return;
    insert += 1 + before;
    if (insert >= row) return;
    moved_row = list->rows[row];
    moved_resource = list->resources[row];
    for (; row > insert; --row) {
        list->rows[row] = list->rows[row - 1];
        list->resources[row] = list->resources[row - 1];
    }
    list->rows[insert] = moved_row;
    list->resources[insert] = moved_resource;
}

/* A page's anchor in its parent list (0: none, or the page is not a row of a stock list). */
static unsigned int page_after_key(unsigned int p)
{
    return pages[p]->parent ? pages[p]->setup_after_key : 0;
}

static void place_setup_rows(void)
{
    const struct xpp_menu_stock_list *list;
    unsigned int e, p, other, before;
    for (e = 0; e < entries; ++e) {
        if (setup_after_key_of(e) && (list = list_of(setup_of(e)))) {
            for (before = 0, other = 0; other < e; ++other)
                if (setup_of(other) == setup_of(e) && setup_after_key_of(other) == setup_after_key_of(e)) ++before;
            place_row(list, entry_item(e), setup_after_key_of(e), before);
        }
        if (custom_save_after_key_of(e)) {
            for (before = 0, other = 0; other < e; ++other)
                if (custom_save_after_key_of(other) == custom_save_after_key_of(e)) ++before;
            place_row(custom_save_list(), entry_item(e), custom_save_after_key_of(e), before);
        }
    }
    for (p = 0; p < page_count; ++p) {
        if (!page_after_key(p) || !(list = list_of(pages[p]->parent->list))) continue;
        for (before = 0, e = 0; e < entries; ++e)
            if (setup_of(e) == pages[p]->parent->list && setup_after_key_of(e) == page_after_key(p)) ++before;
        for (other = 0; other < p; ++other)
            if (page_after_key(other) == page_after_key(p) && pages[other]->parent->list == pages[p]->parent->list)
                ++before;
        place_row(list, PAGE_ITEM + p, page_after_key(p), before);
    }
}

#ifdef XPP_MENU_RELABEL
/* Rebuild one engine list's rows after an item's visible() answer changed: the stock rows,
 * then the entries and visible items/pages, the setup_after_key order again, and the front
 * end told to redraw (xpp_menu_labels_changed). Runs on the `ui` task from an apply; a list
 * that is the open table keeps a stale cursor until its popup closes, then redraws. 0 done,
 * -1 not built yet or not an engine list. */
int xpp_menu_list_refresh(const struct xpp_menu_list *node)
{
    unsigned int l;
    const struct xpp_menu_stock_list *list;
    prepare();
    if (!ready || !node) return -1;
    l = node->list;
    if (l < 1 || l > ENGINE_LISTS || !(list = list_of(l))) return -1;
    build_list_rows(l);
#ifdef XPP_MENU_MOVIE_POSITION
    if (l == XPP_MENU_SETUP_MOVIE) build_list_rows(XPP_MENU_SETUP_MOVIE_POSITION);
#endif
    place_setup_rows();
    if (xpp_menu_labels_changed) xpp_menu_labels_changed();
    return 0;
}
#endif
#ifdef XPP_MENU_ROW_HIDE
/* A SET-UP list without the rows a rule's hide(LIST_PROPERTY, key) removes: rows and their
 * resources move up together, once, when the list is first drawn (resources(), from
 * menu_table_by_key), after the entries' rows were appended; later lookups search by key. */
extern const struct xpp_menu_row_rule __xpp_menu_rows_start[], __xpp_menu_rows_end[];
static int rule_hides(unsigned int property, unsigned int key)
{
    const struct xpp_menu_row_rule *rule;
    for (rule = __xpp_menu_rows_start; rule < __xpp_menu_rows_end; ++rule)
        if (rule->hide && rule->hide(property, key)) return 1;
    return 0;
}

static void hide_rows(const struct xpp_menu_stock_list *list, unsigned int property)
{
    unsigned int from, to = 0;
    for (from = 0; list->rows[from].key != ROW_END; ++from) {
        if (rule_hides(property, list->rows[from].key)) continue;
        if (to != from) list->rows[to] = list->rows[from], list->resources[to] = list->resources[from];
        ++to;
    }
    list->rows[to] = (struct menu_row){ROW_END, 0};
}
#endif

/* The item (or page) a list row belongs to, or 0 for a stock, entry or placeholder row. */
const struct xpp_menu_item *xpp_menu_item_of_row_key(unsigned int key)
{
    /* The menu asks several times for every row it lays out. */
    if (key >= entry_item(xpp_entries) && key < entry_item(entries)) return item(key - ENTRY_ITEM);
    if (key >= PAGE_ITEM && key - PAGE_ITEM < page_count) return pages[key - PAGE_ITEM];
    return 0;
}

int xpp_menu_row_is_action(unsigned int key)
{
    const struct xpp_menu_item *owned = ready ? xpp_menu_item_of_row_key(key) : 0;
    return owned && action_row(owned);
}

int xpp_menu_run_action_row(unsigned int key)
{
    const struct xpp_menu_item *owned = ready ? xpp_menu_item_of_row_key(key) : 0;
    if (!owned || !action_row(owned)) return 0;
    (void)owned->activate(owned, 0x10);
    return 1;
}

#ifdef XPP_MENU_LAYOUT
/* The card's layout (xpp_menu_entries.h, README "Layout"). Placeholder rows take keys
 * PLACEHOLDER_ITEM + n (past every entry and page item: ENTRY_ITEM + XPP_MENU_ENTRIES +
 * XPP_MENU_PAGES <= 0x7f40) and each list's placeholder child: a 0-row table, the shape of an
 * action row's, whose property PLACEHOLDER_PROPERTY no stock code knows; the hooks below
 * answer for both, so stock's own setting code is never asked about a placeholder. */
/* The lists' placeholder children take PLACEHOLDER_ID + 1 .. + XPP_MENU_LAYOUT_LISTS. A target header may move them
 * (XPP_MENU_LIST_PLACEHOLDER_ID; x100f-212: below 0x7f00) when its entries' tables (ENTRY_QUICK_ID + 2e,
 * ENTRY_SETUP_ID + 2e) reach 0x7f61: menu_table_by_key answers an entry's table first, so an overlapping ID would
 * resolve a placeholder child to an entry's table. */
#ifndef XPP_MENU_LIST_PLACEHOLDER_ID
#define XPP_MENU_LIST_PLACEHOLDER_ID 0x7f60
#endif
#ifndef XPP_MENU_PLACEHOLDER_ITEM
#define XPP_MENU_PLACEHOLDER_ITEM 0x7f60
#endif
#ifndef XPP_MENU_PLACEHOLDER_PROPERTY
#define XPP_MENU_PLACEHOLDER_PROPERTY 0x7f7f
#endif
enum {
    PLACEHOLDER_ITEM = XPP_MENU_PLACEHOLDER_ITEM, PLACEHOLDER_PROPERTY = XPP_MENU_PLACEHOLDER_PROPERTY,
    PLACEHOLDER_ID = XPP_MENU_LIST_PLACEHOLDER_ID,
};
_Static_assert(ENTRY_SETUP_ID + 2 * (XPP_MENU_ENTRIES - 1) < PAGE_ID, "entry table IDs overlap page table IDs (XPP_MENU_ENTRIES_MAX too large for XPP_MENU_PAGE_ID)");
_Static_assert(PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS < ENTRY_QUICK_ID || PLACEHOLDER_ID >= ENTRY_SETUP_ID + 2 * (XPP_MENU_ENTRIES - 1),
               "entry table IDs overlap the lists' placeholder table IDs (move XPP_MENU_LIST_PLACEHOLDER_ID)");
_Static_assert(ENTRY_ITEM + XPP_MENU_ENTRIES + XPP_MENU_PAGES <= PLACEHOLDER_ITEM, "placeholder keys overlap item keys");
_Static_assert(ENTRY_PROPERTY + 2 * XPP_MENU_ENTRIES < PLACEHOLDER_PROPERTY, "placeholder property overlaps entries");
#ifdef XPP_MENU_IQ_PAGES
/* Table IDs: the pages' PAGE_ID + p, then their placeholder children PAGE_PLACEHOLDER_ID + p, either all
 * below the lists' placeholder children (PLACEHOLDER_ID + 1 .. + XPP_MENU_LAYOUT_LISTS) or all above. */
#ifdef XPP_MENU_PAGE_PLACEHOLDER_ID
/* A target header may put the pages' placeholder children in a range of their own (x100f-212: 0x7ee0.., between
 * the dynamic pages' value tables and 0x7f00), so XPP_MENU_PAGES can grow past the room above PAGE_ID. */
enum { PAGE_PLACEHOLDER_ID = XPP_MENU_PAGE_PLACEHOLDER_ID };
_Static_assert(PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES <= 0x10000,
               "page placeholder table IDs do not fit the native halfword");
_Static_assert(PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES <= ENTRY_QUICK_ID ||
               PAGE_PLACEHOLDER_ID > ENTRY_SETUP_ID + 2 * (XPP_MENU_ENTRIES - 1),
               "page placeholder table IDs overlap entry table IDs");
_Static_assert(PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES <= PAGE_ID ||
               PAGE_ID + XPP_MENU_PAGES <= PAGE_PLACEHOLDER_ID,
               "page placeholder table IDs overlap page table IDs");
_Static_assert(PLACEHOLDER_ID + 1 >= PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES || PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS < PAGE_PLACEHOLDER_ID,
               "the lists' placeholder table IDs overlap the pages' placeholder table IDs");
_Static_assert((PAGE_ID > PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS ||
                PAGE_ID + XPP_MENU_PAGES <= PLACEHOLDER_ID + 1) &&
               PAGE_ID + XPP_MENU_PAGES <= PLACEHOLDER_PROPERTY,
               "page table IDs overlap placeholder table IDs");
#else
enum { PAGE_PLACEHOLDER_ID = PAGE_ID + XPP_MENU_PAGES };
_Static_assert(PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES <= PLACEHOLDER_ID ||
               PAGE_ID > PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS, "page table IDs overlap placeholder table IDs");
_Static_assert(PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES <= PLACEHOLDER_PROPERTY &&
               PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS < PLACEHOLDER_PROPERTY, "placeholder table IDs overlap");
#endif
#else
_Static_assert(PAGE_ID + XPP_MENU_PAGES <= PLACEHOLDER_ID && PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS < PLACEHOLDER_PROPERTY,
               "placeholder table IDs overlap");
#endif
volatile unsigned int xpp_menu_layout_placeholders;
volatile unsigned int xpp_menu_layout_placed[XPP_MENU_LAYOUT_LISTS];
struct menu_table xpp_menu_placeholder_tables[XPP_MENU_LAYOUT_LISTS];
#ifdef XPP_MENU_IQ_PAGES
struct menu_table xpp_menu_page_placeholder_tables[XPP_MENU_PAGES];
#endif

static int placeholder_key(unsigned int key)
{
    return key >= PLACEHOLDER_ITEM && key < PLACEHOLDER_ITEM + xpp_menu_layout_placeholders;
}

#ifdef XPP_MENU_IQ_PAGES
const struct menu_table *xpp_menu_item_page_table(const struct xpp_menu_item *owned)
{
    int page = page_index(owned->open_page ? owned->open_page : owned);
    return page >= 0 && page_rows_of[page] ? &xpp_menu_pages[page] : 0;
}
#endif

/* An item page's row key in its parent list: PAGE_ITEM + its page, the value
 * menucom_request is asked with for property 6, or 0 when the item is no page
 * of this card, its page has no rows, or the tables are not built yet. */
unsigned int xpp_menu_item_page_row_key(const struct xpp_menu_item *wanted)
{
    int page;
    if (!ready || !wanted) return 0;
    page = page_index(wanted->open_page ? wanted->open_page : wanted);
    return page >= 0 && page_rows_of[page] ? PAGE_ITEM + (unsigned int)page : 0;
}

/* Whether a row's item is wanted or lies under it (rows of a flat page, also nested). */
static int under(const struct xpp_menu_item *owned, const struct xpp_menu_item *wanted)
{
    unsigned int depth;
    for (depth = 0; owned && depth < 4; ++depth, owned = owned->parent_item)
        if (owned == wanted) return 1;
    return 0;
}

static int layout_match(const struct xpp_menu_layout_row *want, const struct menu_row *row)
{
    unsigned int e;
    if (want->stock == XPP_MENU_LAYOUT_STOCK) return row->key < ENTRY_ITEM;
    if (want->stock) return row->child == (unsigned int)want->stock && row->key < ENTRY_ITEM;
    if (want->item && under(xpp_menu_item_of_row_key(row->key), want->item)) return 1;
#ifdef XPP_MENU_IQ_PAGES
    if (want->page && layout_page_index(want->page) >= 0 &&
        row->key == PAGE_ITEM + (unsigned int)layout_page_index(want->page)) return 1;
#endif
    if (want->entry)
        for (e = 0; e < xpp_entries; ++e)
            if (entry(e) == want->entry && row->key == entry_item(e)) return 1;
    return 0;
}

/* Rewrite one list (its rows and lib/menu's resource copies) in the layout's order. Library
 * memory only; the stock rows and resources are never written. */
#ifdef XPP_MENU_IQ_PAGES
/* Stable keys for layout placeholders: refreshing a page reuses its row's
 * allocation instead of consuming another slot from the SD card's budget. */
static const struct xpp_menu_layout_row *placeholder_rows[XPP_MENU_PLACEHOLDERS];
static const struct menu_table *placeholder_owners[XPP_MENU_PLACEHOLDERS];
static unsigned int layout_placeholder_key(const struct menu_table *owner,
                                            const struct xpp_menu_layout_row *row)
{
    unsigned int p;
    for (p = 0; p < xpp_menu_layout_placeholders; ++p)
        if (placeholder_owners[p] == owner && placeholder_rows[p] == row) return PLACEHOLDER_ITEM + p;
    if (p == XPP_MENU_PLACEHOLDERS) return 0;
    placeholder_owners[p] = owner;
    placeholder_rows[p] = row;
    ++xpp_menu_layout_placeholders;
    return PLACEHOLDER_ITEM + p;
}
static void layout_rows(const struct xpp_menu_stock_list *list, unsigned int capacity, const struct menu_table *placeholder,
                        volatile unsigned int *placed_count, const struct xpp_menu_layout *layout)
{
    static struct menu_row rows[IMAGE_STOCK_ROWS + LIST_EXTRA + 1];
    static struct menu_resource res[IMAGE_STOCK_ROWS + LIST_EXTRA];
    static unsigned char used[IMAGE_STOCK_ROWS + LIST_EXTRA];
    unsigned int total = 0, n = 0, added = 0, grouped = 0, r, k, placed;
    if (capacity > IMAGE_STOCK_ROWS + LIST_EXTRA) return;     /* the scratch arrays bound every list */
    while (total < capacity && list->rows[total].key != ROW_END) used[total++] = 0;
    for (r = 0; r < layout->count; ++r) {
        const struct xpp_menu_layout_row *want = &layout->rows[r];
        for (k = 0, placed = 0; k < total; ++k) {
            if (used[k] || !layout_match(want, &list->rows[k])) continue;
            rows[n] = list->rows[k], res[n] = list->resources[k], used[k] = 1;
            ++n, ++placed;
            if (want->stock && want->stock != XPP_MENU_LAYOUT_STOCK) break;
        }
        *placed_count += placed;
        grouped += placed;
        if (want->with_next && r + 1 < layout->count) continue;
        placed = grouped, grouped = 0;
        /* A placeholder only where its group placed nothing, while the list keeps room for all its rows. */
        if (placed || !want->placeholder || total + added == capacity) continue;
        {
            unsigned int key = layout_placeholder_key(placeholder, want);
            if (!key) continue;
            rows[n] = (struct menu_row){key, (unsigned int)placeholder};
        }
        res[n] = list->stock_resources[0];
        res[n].words[list->label_word] = XPP_MENU_TEXT_WORD(*want->placeholder);
        ++n, ++added;
    }
    for (k = 0; k < total; ++k)         /* rows the layout does not name keep their order */
        if (!used[k]) rows[n] = list->rows[k], res[n] = list->resources[k], ++n;
    for (k = 0; k < n; ++k) list->rows[k] = rows[k], list->resources[k] = res[k];
    list->rows[n] = (struct menu_row){ROW_END, 0};
}

static void layout_list(const struct xpp_menu_stock_list *list, unsigned int l,
                        const struct xpp_menu_layout *layout)
{
    xpp_menu_placeholder_tables[l - 1] = XPP_MENU_TABLE(
        (unsigned short)list->popup.index, PLACEHOLDER_PROPERTY, 8, (unsigned int)list->table, 0, 0,
        PLACEHOLDER_ID + l, XPP_HEAD_KIND(list->popup), XPP_HEAD_FLAGS(list->popup));
    layout_rows(list, list->stock_rows + list_extra(l), &xpp_menu_placeholder_tables[l - 1],
                &xpp_menu_layout_placed[l - 1], layout);
}

#else
static void layout_list(const struct xpp_menu_stock_list *list, unsigned int l,
                        const struct xpp_menu_layout *layout)
{
    static struct menu_row rows[IMAGE_STOCK_ROWS + LIST_EXTRA + 1];
    static struct menu_resource res[IMAGE_STOCK_ROWS + LIST_EXTRA];
    static unsigned char used[IMAGE_STOCK_ROWS + LIST_EXTRA];
    unsigned int capacity = list->stock_rows + list_extra(l);
    unsigned int total = 0, n = 0, added = 0, grouped = 0, r, k, placed;
    if (capacity > IMAGE_STOCK_ROWS + LIST_EXTRA) return;     /* the scratch arrays bound every list */
    while (total < capacity && list->rows[total].key != ROW_END) used[total++] = 0;
    xpp_menu_placeholder_tables[l - 1] = XPP_MENU_TABLE(
        (unsigned short)list->popup.index, PLACEHOLDER_PROPERTY, 8, (unsigned int)list->table, 0, 0,
        PLACEHOLDER_ID + l, XPP_HEAD_KIND(list->popup), XPP_HEAD_FLAGS(list->popup));
    for (r = 0; r < layout->count; ++r) {
        const struct xpp_menu_layout_row *want = &layout->rows[r];
        for (k = 0, placed = 0; k < total; ++k) {
            if (used[k] || !layout_match(want, &list->rows[k])) continue;
            rows[n] = list->rows[k], res[n] = list->resources[k], used[k] = 1;
            ++n, ++placed;
            if (want->stock && want->stock != XPP_MENU_LAYOUT_STOCK) break;
        }
        xpp_menu_layout_placed[l - 1] += placed;
        grouped += placed;
        if (want->with_next && r + 1 < layout->count) continue;
        placed = grouped, grouped = 0;
        /* A placeholder only where its group placed nothing, while the list keeps room for all its rows. */
        if (placed || !want->placeholder || total + added == capacity ||
            xpp_menu_layout_placeholders == XPP_MENU_PLACEHOLDERS) continue;
        rows[n] = (struct menu_row){ PLACEHOLDER_ITEM + xpp_menu_layout_placeholders,
                                     (unsigned int)&xpp_menu_placeholder_tables[l - 1] };
        res[n] = list->stock_resources[0];
        res[n].words[list->label_word] = XPP_MENU_TEXT_WORD(*want->placeholder);
        ++n, ++added, ++xpp_menu_layout_placeholders;
    }
    for (k = 0; k < total; ++k)         /* rows the layout does not name keep their order */
        if (!used[k]) rows[n] = list->rows[k], res[n] = list->resources[k], ++n;
    for (k = 0; k < n; ++k) list->rows[k] = rows[k], list->resources[k] = res[k];
    list->rows[n] = (struct menu_row){ROW_END, 0};
}
#endif

#ifdef XPP_MENU_IQ_PAGES
/* Debug/tests: rows the page layouts placed (all pages). */
volatile unsigned int xpp_menu_layout_page_placed;
/* A shown page's layout: its rows in the layout's order, with placeholders (each page's placeholder
 * child opens from that page). The record template is the page's first row's (title in word 0). */
static void layout_page(unsigned int p)
{
    struct xpp_menu_stock_list page = {
        (char *)&xpp_menu_pages[p], PAGE_RESOURCE_RECORDS(p), 0, page_label_word(p), { page_menu(p) },
        PAGE_ROW_RECORDS(p), PAGE_RESOURCE_RECORDS(p), 0 };
    xpp_menu_page_placeholder_tables[p] = XPP_MENU_TABLE(
        (unsigned short)page_menu(p), PLACEHOLDER_PROPERTY, 8, (unsigned int)&xpp_menu_pages[p], 0, 0,
        PAGE_PLACEHOLDER_ID + p, XPP_PAGE_KIND, XPP_PAGE_FLAGS);
    layout_rows(&page, PAGE_CAPACITY(p), &xpp_menu_page_placeholder_tables[p], &xpp_menu_layout_page_placed,
                page_layout_of[p]);
}
#endif

static void apply_layouts(void)
{
    unsigned int i;
    if (!xpp_menu_layouts || !&xpp_menu_layout_count) return;
    for (i = 0; i < xpp_menu_layout_count; ++i)
        if (xpp_menu_layouts[i].list >= 1 && xpp_menu_layouts[i].list <= ENGINE_LISTS &&
            list_of(xpp_menu_layouts[i].list))
            layout_list(list_of(xpp_menu_layouts[i].list), xpp_menu_layouts[i].list, &xpp_menu_layouts[i]);
}
#endif

/* The stock value lists' resources (seg5 data) with the entries' appended. */
static void replace_quick_choices(unsigned int appended)
{
    const struct xpp_menu_quick_replacement *policy = &xpp_menu_quick_replacement;
    unsigned int choice, retired, empty, item_row, retired_row, empty_row, e, i;
    if (!policy) return;
    choice = retired = empty = QUICK_STOCK_ROWS;
    item_row = retired_row = empty_row = SELECTABLE_STOCK_ROWS;
    for (i = 0; i < QUICK_STOCK_ROWS; ++i) {
        unsigned int key = quick_menu_item_rows[i].key;
        if (key == policy->choice_key) choice = i;
        if (key == policy->retired_key) retired = i;
        if (key == policy->empty_key) empty = i;
    }
    for (i = 0; i < SELECTABLE_STOCK_ROWS; ++i) {
        unsigned int key = quick_selectable_rows[i].key;
        if (key == policy->item_key) item_row = i;
        if (key == policy->retired_item) retired_row = i;
        if (key == policy->empty_item) empty_row = i;
    }
    for (e = 0; e < xpp_entries && entry(e) != policy->entry; ++e) {}
    if (e == xpp_entries || choice == QUICK_STOCK_ROWS || retired == QUICK_STOCK_ROWS ||
        empty == QUICK_STOCK_ROWS || item_row == SELECTABLE_STOCK_ROWS ||
        retired_row == SELECTABLE_STOCK_ROWS || empty_row == SELECTABLE_STOCK_ROWS) {
        xpp_menu_status |= STATUS_BAD_ENTRY;
        return;
    }
    xpp_menu_entries_selectable_rows[item_row].child = (unsigned int)&xpp_menu_quick[e];
    xpp_menu_entries_selectable_rows[retired_row].child = quick_selectable_rows[empty_row].child;
    quick_resources[choice].words[0] = TAG | title_label(e);
    quick_resources[choice].words[2] = TAG | title_label(e);
    quick_resources[choice].words[4] = quick_list_icon_of(e);
    for (i = retired; i < QUICK_STOCK_ROWS + appended; ++i) {
        xpp_menu_entries_quick_rows[i] = xpp_menu_entries_quick_rows[i + 1];
        if (i + 1 < QUICK_STOCK_ROWS + appended) quick_resources[i] = quick_resources[i + 1];
    }
    quick_replacement = policy;
    if (policy->retired_default)
        for (e = 0; e < entries; ++e) {
            const char *identity = 0;
            const struct xpp_menu_setting *record;
            if (!is_item(e)) identity = entry(e)->identity;
            else
                for (record = __x70_menu_settings_start; record < __x70_menu_settings_end; ++record)
                    if (record->item == item(e)) identity = record->name;
            if (identity && same_text(identity, policy->retired_default)) quick_default = (int)e;
        }
}

static void resources(void)
{
    static int copied;
    unsigned int n, e, mapped, q = 0;
    unsigned char order[STOCK_ORDER_ROWS];
    int ordered;
    prepare();
    if (refused) { copied = 1; return; }
    if (copied) return;
    for (n = 0; n < QUICK_STOCK_ROWS; ++n) quick_resources[n] = quick_menu_item_resources[n];
    for (e = 1; e <= ENGINE_LISTS; ++e)
        if (list_of(e)) {
            const struct xpp_menu_stock_list *list = list_of(e);
            ordered = stock_order(e, list, order);
            for (n = 0; n < list->stock_rows; ++n) {
                unsigned int label = e == XPP_MENU_SETUP_BUTTONS && xpp_menu_stock_fn_label ?
                    xpp_menu_stock_fn_label(0, list->rows[n].key) : 0;
                list->resources[n] = list->stock_resources[ordered ? order[n] : n];
                if (label) list->resources[n].words[list->label_word] = label;
            }
        }
    if (custom_save_list())
        for (n = 0; n < custom_save_list()->stock_rows; ++n)
            custom_save_list()->resources[n] = custom_save_list()->stock_resources[n];
    if (xpp_menu_stock_copy) xpp_menu_stock_copy();
    place_setup_rows();
    for (n = 0; n < FUNC_STOCK_ROWS + XPP_MENU_ENTRIES; ++n) {
        mapped = fn_entry_by_row[n];
        if (mapped) {
            e = mapped - 1;
            func_resources[n].words[1] = fn_icon_of(e);
            func_resources[n].words[2] = assignment_title_of(e);
        } else if (fn_stock_row_by_row[n]) {
            unsigned int label = xpp_menu_stock_fn_label ?
                xpp_menu_stock_fn_label(1, xpp_menu_entries_func_rows[n].key) : 0;
            func_resources[n] = setup_func_set_resources[fn_stock_row_by_row[n] - 1];
            if (label) func_resources[n].words[2] = label;
        }
    }
    for (e = 0; e < entries; ++e) {
        if (!assignable_entry(e, XPP_MENU_EXCLUDE_Q)) continue;
        quick_resources[QUICK_STOCK_ROWS + q].words[0] = assignment_title_of(e);
        quick_resources[QUICK_STOCK_ROWS + q].words[2] = assignment_title_of(e);
        quick_resources[QUICK_STOCK_ROWS + q].words[4] = quick_list_icon_of(e);
        ++q;
    }
    replace_quick_choices(q);
#ifdef XPP_MENU_ROW_HIDE
    /* Optional stock lists (for example the movie tab) may have no provider. */
    for (e = 1; e <= ENGINE_LISTS; ++e)
#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PROPERTY
        if (list_of(e))
            hide_rows(list_of(e), e == XPP_MENU_SETUP_RAW_CONVERSION ?
                      XPP_STOCK_SECTION_RAW_CONVERSION_PROPERTY : LIST_PROPERTY);
#elif defined(XPP_MENU_CONNECTION)
        if (list_of(e))
            hide_rows(list_of(e), e == XPP_MENU_SETUP_CONNECTION ? XPP_STOCK_SECTION_CONNECTION_PROPERTY :
                      LIST_PROPERTY);
#else
        if (list_of(e)) hide_rows(list_of(e), LIST_PROPERTY);
#endif
#endif
#ifdef XPP_MENU_LAYOUT
    apply_layouts();
#endif
#if XPP_MENU_SETUP_ROOT_POPUP != XPP_MENU_SETUP_POPUP
    /* The popup screen of a section-list row (XPP_MENU_SETUP_ROOT_POPUP) draws the list behind it in the
     * sub-list style, label in word 2: give every section row (stock, item, placeholder) its word-1 label there. */
    for (n = 0; xpp_menu_entries_setup_root_rows[n].key != ROW_END; ++n)
        if (!FM_Menu_setupRootResources[n].words[2]) FM_Menu_setupRootResources[n].words[2] = FM_Menu_setupRootResources[n].words[1];
#endif
    if (xpp_menu_status) { refuse_menu(); copied = 1; return; }
    copied = 1;
}

static unsigned int fn_index(void)
{
    return *XPP_UI_INFO_FN_INDEX;
}

extern unsigned int fn_index_property(unsigned int index);

/* Setting codes; a target header overrides them where its body numbers them differently. */
#ifndef XPP_SETP_FUNC_SET
#define XPP_SETP_FUNC_SET 0x1cc     /* X-T20 FUNC1_SET */
#endif
#ifndef XPP_SETP_QMENU
#define XPP_SETP_QMENU 0x161        /* X-T20 QMENU slot 1 */
#endif
enum {
    FUNC_PROPERTY = XPP_FN_PROPERTY,   /* FUNC1_SET .. : the Fn buttons' values, every value of fn_index_property */
    FUNC_PROPERTIES = XPP_FN_PROPERTIES,
    Q_PROPERTY = XPP_Q_PROPERTY, Q_PROPERTIES = XPP_Q_PROPERTIES,   /* the QMENU slots */
    MENUCOM_PROPERTY = XPP_MENUCOM_PROPERTY,   /* conv_lookup table: Q values <-> UI_MENUCOM items */
};
_Static_assert(FUNC_PROPERTIES <= 32 && Q_PROPERTIES <= 32, "an entry's Fn buttons and Q slots are the bits of one word");

static int func_property(unsigned int property)
{
    return property >= FUNC_PROPERTY && property < FUNC_PROPERTY + FUNC_PROPERTIES;
}

static int quick_property(unsigned int property)
{
    return property >= Q_PROPERTY && property < Q_PROPERTY + Q_PROPERTIES;
}

/* The entry owning bit in owned, or -1. */
static int owner(volatile unsigned int *owned, unsigned int bit)
{
    unsigned int e;
    for (e = 0; e < entries; ++e) if (owned[e] >> bit & 1) return (int)e;
    return -1;
}

/* The entry a FUNCx property is assigned to, or -1. */
static int func_owner(unsigned int property)
{
    return func_property(property) ? owner(xpp_menu_fn_owned, property - FUNC_PROPERTY) : -1;
}

/* The value list's property is FUNC1_SET for every Fn button: setp_apply_row's
 * case 0x1cc (0x14fbc78) stores to fn_index_property(ui_info +0x82b4), the Fn
 * button being set (the byte fn_button_press reads). */
static unsigned int assigned_property(unsigned int property)
{
    return property == FUNC_PROPERTY ? fn_index_property(fn_index()) : property;
}

/* Q menu. EDIT/SAVE QUICK MENU (SETUP_BUTTON_TBL row 0 -> RECMENU_QMENU_SET_TBL
 * 0xe84484, 16 rows, each child 0xebb660) edits a slot in
 * RECMENU_QMENU_SELECT1_TBL (ID 460, property 0x161 for every slot:
 * setp_apply_row's case 0x161 (0x14fc9b0) stores to 0x161 + ui_info +0xbc57,
 * the slot being edited). The Q screen (0x14efce8) reads each slot with
 * setp_get, converts it with conv_lookup(6, value, 1, 0) to a UI_MENUCOM item
 * and finds the item's popup table in QUICK_SELECTABLE_TBL (ID 3, rows {item,
 * table}) through 0x138b5f4(3, item); the tile draws the table's current row
 * (resource word 4). */
static unsigned int quick_slot(void)
{
    return *XPP_UI_INFO_QUICK_SLOT;
}

static int quick_assigned(void)
{
    unsigned int e;
    if (quick_default >= 0) return 1;
    for (e = 0; e < entries; ++e) if (xpp_menu_q_owned[e]) return 1;
    return 0;
}

static unsigned int field_key(unsigned int list, unsigned int field);

/* A slot's entry: the one assigned to it, else retired_default while the slot
 * still holds the retired choice (stock's stored value, read past the hook). */
static int quick_owner(unsigned int slot)
{
    int e;
    if (slot >= Q_PROPERTIES) return -1;
    e = owner(xpp_menu_q_owned, slot);
    if (e < 0 && quick_default >= 0 &&
        field_key(Q_PROPERTY, Q_PROPERTY + slot) == quick_replacement->retired_key &&
        assignable_entry((unsigned int)quick_default, XPP_MENU_EXCLUDE_Q))
        e = quick_default;
    return e;
}

/* The entry a FUNCx or QMENU property shows, or -1; 0x161 in the edit list is the edited slot. */
static int property_owner(unsigned int property)
{
    if (func_property(property)) return func_owner(assigned_property(property));
    if (property == Q_PROPERTY) return quick_owner(quick_slot());
    return -1;
}

/* setp_get (0xb510b8) -> its body (property, 0) -> stored value. The seg5
 * wrappers lie beyond branch range (+-32 MiB) of the mod region. */
int setp_get_hook(unsigned int *args)
{
    int e;
    if (!menu_mode() || !ready || !quick_property(args[0])) return 0;
    e = quick_owner(args[0] - Q_PROPERTY);
    if (e < 0) return 0;
    args[0] = entry_key((unsigned int)e);
    return 1;
}

/* conv_lookup (0xb524e8) -> its body (property, value, direction, n): for
 * property 6, direction 1 maps a Q value to its UI_MENUCOM item, direction 0
 * the item back. */
int conv_lookup_hook(unsigned int *args)
{
    unsigned int e;
    if (!menu_mode() || !ready || args[0] != MENUCOM_PROPERTY || !quick_assigned()) return 0;
    for (e = 0; e < entries; ++e) {
        /* Stock asks often: the cheap comparison first, the entry's visibility only for a match. */
        if (args[2] == 1 ? args[1] != entry_key(e) : args[2] != 0 || args[1] != entry_item(e)) continue;
        if (!assignable_entry(e, XPP_MENU_EXCLUDE_Q)) continue;
        args[0] = args[2] == 1 ? entry_item(e) : entry_key(e);
        return 1;
    }
    return 0;
}

/* An entry the next Fn press opens in place of the pressed button's own (-1: none). A target whose stock key handlers
 * skip fn_button_press for some Fn buttons (xp4/xpro3-200/fn_keys.c) sends their press on as Fn1's with this set; the
 * chooser's opening and the next other key clear it. */
volatile int xpp_menu_fn_virtual_entry = -1;

/* The entry assigned to the Fn button of stock index index (fn_index_property's argument), or -1. */
int xpp_menu_fn_index_owner(unsigned int index)
{
    prepare();
    return func_owner(fn_index_property(index));
}

/* The entry the pressed Fn button opens, or -1. */
static int fn_entry(void)
{
    if (xpp_menu_fn_virtual_entry >= 0 && (unsigned int)xpp_menu_fn_virtual_entry < entries)
        return xpp_menu_fn_virtual_entry;
    return func_owner(fn_index_property(fn_index()));
}

/* fn_button_press(void): nonzero enters the menu state. */
int fn_button_press_hook(unsigned int *args)
{
    int e;
    if (ui_mode != MODE_REC) return 0;
    prepare();
    e = fn_entry();
    if (e < 0) return 0;
#if !defined(XPP_MENU_FN_DISPATCH) && !defined(XPP_MENU_FN_KEYS)
    if (is_item((unsigned int)e) && fn_action_item(item((unsigned int)e))) {
        item((unsigned int)e)->fn_action(item((unsigned int)e));
        args[0] = 0;
        return 1;
    }
#endif
    args[0] = 1;
    return 1;
}

#ifdef XPP_MENU_FN_DISPATCH
/* An Fn-only row's button acts in stock's function dispatch
 * (XPP_MENU_FN_DISPATCH target symbol), not here. Answering 0 from fn_button_press shows the
 * function-unavailable state and stalls the emulator's timer task, so the press answers 1
 * (available) and the dispatch runs fn_action instead of the stock function. */
int fn_function_dispatch_hook(unsigned int *args)
{
    int e;
    prepare();
    e = fn_entry();
    if (e < 0 || !FN_ONLY((unsigned int)e)) return 0;
    item((unsigned int)e)->fn_action(item((unsigned int)e));
    args[0] = 1;
    return 1;
}
FM_HOOK_ENTRY_ARGS(fn_function_dispatch, fn_function_dispatch_hook);
#endif

extern int fn_record_menu_open(unsigned int key);

/* fn_open_chooser(void): records the menu open for the button's FUNCx value. */
int fn_open_chooser_hook(unsigned int *args)
{
    int e;
    prepare();
    e = fn_entry();
    chooser = 0;
    if (e < 0) return 0;
    if (entry_hidden((unsigned int)e) || show_values((unsigned int)e) ||
        !count_of((unsigned int)e)) { args[0] = 0; return 1; }
    if (e < 0 || FN_ONLY((unsigned int)e)) return 0;
    chooser_records((unsigned int)e);
    chooser = 1 + e;
    args[0] = fn_record_menu_open(PIXEL_CHOOSER_KEY);
    xpp_menu_fn_virtual_entry = -1;
    return 1;
}

/* An exact table address can name only an element of the live array. */
static int table_index(unsigned int address, const struct menu_table *tables, unsigned int count)
{
    unsigned int offset = address - (unsigned int)tables;
    if (offset >= count * sizeof *tables || offset % sizeof *tables) return -1;
    return (int)(offset / sizeof *tables);
}

/* The page the open table belongs to (the page or a page row's option table), or -1. */
static int open_page(void)
{
    unsigned int table = *(volatile unsigned int *)menu_node;
    int page = table_index(table, xpp_menu_pages, page_count);
    int e;
    if (page >= 0) return page;
    e = table_index(table, xpp_menu_setup_options, entries);
    return e < 0 ? -1 : page_of((unsigned int)e);
}

#ifndef XPP_MENU_IQ_PAGES
/* The page that answers a search for its number. Stock's node keeps its last table when the menu closes. While stock
 * opens the menu again, menu_open still 0, it looks SET UP's own pages up by number and writes their parent, the SET UP
 * list of the still, movie or playback menu (X-S10 3.11 0x01022e04, X-T4 2.12 0x01022d7c). With a page of ours left in
 * the node that write is not for it: on the X-T4 FILM EFFECTS got SET UP as its parent. Stock's search for the page it
 * opens comes with menu_open set. X-Processor Pro bodies answer as before: whether menu_open is set in their SET UP was
 * not looked at. */
static int searched_page(void)
{
#ifdef XP4_TARGET
    if (!menu_open) return -1;
#endif
    return open_page();
}
#endif

#ifdef FM_XT20_STOCK_MENU
extern char menu_complete_operation[], menu_complete_operation_return[];
#ifdef XPP_MENU_PREVIEW_APPLY_ROW_RETURN
/* The target names the call that previews a row in Fn Film Simulation, so
 * its chooser is known. Other bodies apply every stock row the same way. */
enum { XT20_FN_FILM_TABLE = 11 };
extern void FM_LutEngine_stockApply(unsigned int property) __attribute__((weak));

static __attribute__((noinline)) const struct menu_table *xt20_fn_film_table(void)
{
    const struct menu_table *table = xpp_menu_current_table();
    if (table && (table->id == XT20_FN_FILM_TABLE ||
        (table->parent && ((const struct menu_table *)table->parent)->id == XT20_FN_FILM_TABLE)))
        return table;
    return 0;
}

/* Fn SET checkpoints its existing preview without a second apply call. */
static __attribute__((noinline)) void xt20_fn_film_set(void)
{
    if (!FM_LutEngine_stockApply || ui_mode != MODE_REC) return;
    const struct menu_table *table = xt20_fn_film_table();
    unsigned int raw = ((volatile unsigned int *)menu_node)[2];
    if (table && xpp_menu_current_row_selectable(raw) && !table->rows[raw].child)
        FM_LutEngine_stockApply(XPP_SETP_FILM_SIM);
}
#endif

int FM_Menu_completeOperation(unsigned int *args)
{
    int page;
    /* Stock has already closed the node. Its completion classifies the
     * borrowed SAVE DATA SET-UP screen key as a redraw, bypassing capture
     * exit. Classify a generated REC page by its native tab at this call;
     * the node and the screen key still belong to its actual table. */
    if (args[-1] != (unsigned int)menu_complete_operation_return ||
        args[0] != 2 || args[1] != PAGE_KEY || menu_open || !ready || refused)
        return 0;
    page = open_page();
    if (page >= 0 && rec_tab_list(page_list[page])) {
        const struct xpp_menu_stock_list *list = list_of(page_list[page]);
        if (list) {
            const struct menu_table *tab = (const struct menu_table *)list->table;
            args[1] = tab->index & 0xff;
        }
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS_WHEN_BYTE(menu_complete_operation, FM_Menu_completeOperation, ui_mode, 3); /* MODE_REC */
#endif

#ifdef XPP_MENU_DYNAMIC
/* Dynamic pages (xpp_menu_entries.h, README "Dynamic pages"). Page d is xpp_menu_dynamic_tables[d]: a list table of
 * the I.Q. list's screen whose rows are slots first[d] .. first[d] + capacity - 1. A slot's row key is DYN_KEY + slot,
 * its child the slot's value table (property DYN_PROPERTY + slot, one row of key 0 whose resource names the value
 * text, or no rows for a row without a value, the shape of an action row's child). Row titles, values and the page
 * title are XPP_MENU_TEXT records in library memory whose text pointers the build and refresh set, so the label hook
 * draws them at any length. IDs: stock menu tables use IDs <= 0x25c, indices <= 0x782 and properties <= 0x42b
 * (x100f-212.h, static scan of units 5/6/7), and item keys are below 0x800, so the 0x7800..0x7eff words below meet no
 * stock table, property or row key, and stay below the engine's own 0x7f00.. numbers. */
#ifndef XPP_MENU_DYNAMIC_PAGES_MAX
#define XPP_MENU_DYNAMIC_PAGES_MAX 8
#endif
#ifndef XPP_MENU_DYNAMIC_ROWS_MAX
#define XPP_MENU_DYNAMIC_ROWS_MAX 192
#endif
#ifndef XPP_MENU_DYNAMIC_VALUE_ID
#define XPP_MENU_DYNAMIC_VALUE_ID 0x7d00
#endif
enum {
    DYN_PAGES = XPP_MENU_DYNAMIC_PAGES_MAX, DYN_ROWS = XPP_MENU_DYNAMIC_ROWS_MAX,
    DYN_KEY = 0x7800, DYN_PROPERTY = 0x7a00, DYN_ID = 0x7c00, DYN_VALUE_ID = XPP_MENU_DYNAMIC_VALUE_ID,
};
/* Stock numbers (x100f-212.h, static scan of units 5/6/7): table IDs <= 0x25c, menu indices <= 0x782, properties
 * <= 0x42b, item keys < 0x800. Every dynamic row key, property and table ID starts above all of them. */
_Static_assert(DYN_KEY >= 0x800 && DYN_PROPERTY > 0x782 && DYN_ID > 0x782 && DYN_VALUE_ID > 0x782,
               "dynamic page numbers reach stock row keys, properties or table IDs");
_Static_assert(DYN_KEY + DYN_ROWS <= DYN_PROPERTY && DYN_PROPERTY + DYN_ROWS <= DYN_ID &&
               DYN_ID + DYN_PAGES <= DYN_VALUE_ID && DYN_VALUE_ID + DYN_ROWS <= 0x7f00, "dynamic page numbers overlap");
#if defined(XPP_MENU_IQ_PAGES) && defined(XPP_MENU_PAGE_PLACEHOLDER_ID)
_Static_assert(DYN_VALUE_ID + DYN_ROWS <= PAGE_PLACEHOLDER_ID || PAGE_PLACEHOLDER_ID + XPP_MENU_PAGES <= DYN_VALUE_ID,
               "dynamic value table IDs overlap the pages' placeholder children");
#endif
#ifdef XPP_MENU_LAYOUT
_Static_assert(DYN_VALUE_ID + DYN_ROWS <= PLACEHOLDER_ID + 1 || PLACEHOLDER_ID + XPP_MENU_LAYOUT_LISTS < DYN_ID,
               "dynamic table IDs overlap the lists' placeholder children");
#endif
struct menu_table xpp_menu_dynamic_tables[DYN_PAGES];
struct menu_table xpp_menu_dynamic_values[DYN_ROWS];
struct menu_row FM_Menu_dynamicRows[DYN_ROWS + DYN_PAGES];
struct menu_resource FM_Menu_dynamicResources[DYN_ROWS], FM_Menu_dynamicValueResources[DYN_ROWS];
static struct xpp_menu_text dyn_labels[DYN_ROWS], dyn_values[DYN_ROWS], dyn_titles[DYN_PAGES];
static const struct menu_row dyn_one_row[2] = {{0, 0}, {ROW_END, 0}};
static unsigned int dyn_pages, dyn_first[DYN_PAGES], dyn_count[DYN_PAGES], dyn_built[DYN_PAGES];
static int dyn_initial[DYN_PAGES];           /* cursor row for the open's first cursor query, -1 none */
/* The row whose child an open swapped for the pushed page, put back at the next key press. */
static struct menu_row *dyn_swapped;
static unsigned int dyn_swapped_child;
volatile unsigned int xpp_menu_dynamic_counts[4];   /* tests: opens, activates, ups, exits */
extern volatile unsigned char menu_open;

/* Pages are numbered owner by owner: xpp_menu_dynamic_pages (recipes) from 0, then xpp_menu_dynamic_extra_pages (a
 * second owner, aspect-ratio's EDIT ASPECT RATIOS) from xpp_menu_dynamic_extra_base(), xpp_menu_dynamic_third_pages
 * (hide-films' HIDE FILMS), xpp_menu_dynamic_fourth_pages, xpp_menu_dynamic_fifth_pages
 * (menu-order's FILM EFFECTS) and xpp_menu_dynamic_seventh_pages (tone-effects' MONOCHROMATIC COLOR), each from its base. Every owner is weak: a card without it numbers the next from the
 * same base. */
struct dyn_owner { const struct xpp_menu_dynamic *const *pages; const unsigned int *count; };
static const struct dyn_owner dyn_owners[] = {
    { xpp_menu_dynamic_pages, &xpp_menu_dynamic_page_count },
    { xpp_menu_dynamic_extra_pages, &xpp_menu_dynamic_extra_page_count },
    { xpp_menu_dynamic_third_pages, &xpp_menu_dynamic_third_page_count },
    { xpp_menu_dynamic_fourth_pages, &xpp_menu_dynamic_fourth_page_count },
    { xpp_menu_dynamic_fifth_pages, &xpp_menu_dynamic_fifth_page_count },
    { xpp_menu_dynamic_seventh_pages, &xpp_menu_dynamic_seventh_page_count },   /* tone-effects' MONOCHROMATIC COLOR (x100f-tonefx) */
    { FM_FilmEditor_pages, &FM_FilmEditor_pageCount },
};
enum { DYN_OWNERS = sizeof dyn_owners / sizeof dyn_owners[0] };
static unsigned int dyn_owner_count(unsigned int o)
{
    return dyn_owners[o].pages && dyn_owners[o].count ? *dyn_owners[o].count : 0;
}
static unsigned int dyn_base(unsigned int owner)
{
    unsigned int o, n = 0;
    for (o = 0; o < owner && o < DYN_OWNERS; ++o) n += dyn_owner_count(o);
    return n;
}
static const struct xpp_menu_dynamic *dyn(unsigned int d)
{
    unsigned int o, n;
    for (o = 0; o < DYN_OWNERS; ++o) {
        n = dyn_owner_count(o);
        if (d < n) return dyn_owners[o].pages[d];
        d -= n;
    }
    return 0;
}
unsigned int xpp_menu_dynamic_extra_base(void) { return dyn_base(1); }
unsigned int xpp_menu_dynamic_third_base(void) { return dyn_base(2); }
unsigned int xpp_menu_dynamic_fourth_base(void) { return dyn_base(3); }
unsigned int xpp_menu_dynamic_fifth_base(void) { return dyn_base(4); }
unsigned int xpp_menu_dynamic_seventh_base(void) { return dyn_base(5); }
unsigned int FM_Menu_filmEditorBase(void) { return dyn_base(DYN_OWNERS - 1); }
static unsigned int dyn_row_base(unsigned int d) { return dyn_first[d] + d; }   /* each page's rows end with ROW_END */
static const char *nonempty(const char *text) { return text && *text ? text : " "; }

/* Item rows (xpp_menu_dynamic .item, x100f-entries): a row served by an X70_MENU_ITEM keeps that item's value popup.
 * Its choices take value-pool slots after the entries' (prepare reserves them per slot from the item a page names for
 * that row): slot c's choice v is pool slot dyn_choice_base[c] + v, its row value_rows[entries + that slot] (one more
 * slot ends the list with {ROW_END, 0}), its resource setup_option_resources[that slot] and its label labels[] at
 * XPP_MENU_ENTRIES + that slot, the very records an entry's SET-UP option popup uses, so the popup is drawn, moved,
 * applied and restored as an item's popup on an engine page is. dyn_live[c] is the item while the built row is one,
 * else 0 (the row is the page's own: label/value/activate). */
static const struct xpp_menu_item *dyn_live[DYN_ROWS];
/* On a page with item rows every row's label is a tagged label (TAG | XPP_MENU_ENTRIES + dyn_label_slot - 1, a pool
 * slot's label copied as an entry's title is), as an engine page row's is: stock places a row's value popup from that
 * word (a text record there put the popup at its far left, over the row's label). 0: the row's text record. */
static unsigned short dyn_label_slot[DYN_ROWS];
static unsigned short dyn_choice_base[DYN_ROWS];
static unsigned char dyn_choice_reserve[DYN_ROWS], dyn_choice_count[DYN_ROWS];
volatile unsigned int xpp_menu_dynamic_choices_used;   /* tests: value-pool slots the item rows reserved */

/* Pool slots an item's popup needs (its choice capacity), 0 for an item without values. */
static unsigned int dyn_item_reserve(const struct xpp_menu_item *owned)
{
    unsigned int n;
    if (!owned || !owned->label || owned->page || !choices_count(owned)) return 0;
    if (!owned->dynamic_choices) return choices_count(owned);
    n = owned->choice_capacity < XPP_MENU_VALUES ? owned->choice_capacity : XPP_MENU_VALUES;
    return n ? n : choices_count(owned);
}
static const struct xpp_menu_item *dyn_page_item(const struct xpp_menu_dynamic *page, unsigned int row)
{
    return page && page->item && row < page->capacity ? page->item(row) : 0;
}
/* Whether any dynamic page names this item for one of its rows (prepare: such an item takes no entry). */
static int dyn_claims(const struct xpp_menu_item *owned)
{
    unsigned int o, k, r;
    for (o = 0; o < DYN_OWNERS; ++o)
        for (k = 0; k < dyn_owner_count(o); ++k)
            for (r = 0; dyn_owners[o].pages[k] && dyn_owners[o].pages[k]->item && r < dyn_owners[o].pages[k]->capacity; ++r)
                if (dyn_owners[o].pages[k]->item(r) == owned) return 1;
    return 0;
}

/* Slots for every declared page (prepare, once). */
static void dyn_prepare(void)
{
    unsigned int d, used = 0, n = dyn_base(DYN_OWNERS), r, pool = xpp_menu_values_used, need;
    if (!n) return;
    for (d = 0; d < n && d < DYN_PAGES; ++d) {
        unsigned int capacity = dyn(d)->capacity;
        if (!capacity || used + capacity > DYN_ROWS) { xpp_menu_status |= STATUS_TOO_MANY; break; }
        dyn_first[d] = used;
        used += capacity;
        for (r = 0; r < capacity; ++r) {    /* an item row's choices: pool slots after the entries' */
            if (dyn(d)->item && pool + 1 <= VALUE_POOL) dyn_label_slot[dyn_first[d] + r] = (unsigned short)(1 + pool++);
            need = dyn_item_reserve(dyn_page_item(dyn(d), r));
            if (!need) continue;
            if (pool + need + 1 > VALUE_POOL) { xpp_menu_status |= STATUS_TOO_MANY; continue; }
            dyn_choice_base[dyn_first[d] + r] = (unsigned short)pool;
            dyn_choice_reserve[dyn_first[d] + r] = (unsigned char)need;
            pool += need + 1;
        }
        FM_Menu_dynamicRows[dyn_row_base(d)] = (struct menu_row){ROW_END, 0};
        dyn_initial[d] = -1;
        dyn_titles[d] = (struct xpp_menu_text){ XPP_MENU_TEXT_MAGIC, " " };
        xpp_menu_dynamic_tables[d] = XPP_MENU_TABLE(XPP_MENU_IQ, LIST_PROPERTY, 8, 0,
            &FM_Menu_dynamicRows[dyn_row_base(d)], &FM_Menu_dynamicResources[dyn_first[d]], DYN_ID + d,
            XPP_PAGE_KIND, XPP_PAGE_FLAGS);
    }
    if (d < n) xpp_menu_status |= STATUS_TOO_MANY;
    xpp_menu_dynamic_choices_used = pool - xpp_menu_values_used;
    dyn_pages = d;
}

/* An item row's label: the item's (label_text when it has one). */
static const char *dyn_item_label(const struct xpp_menu_item *owned)
{
#ifdef XPP_MENU_LABEL_TEXT
    if (owned->label_text) return owned->label_text(owned);
#endif
    return owned->label;
}

/* Tagged copies of labels longer than a label holds (x100f-tonefx: FILM EFFECTS' "HIGHLIGHT ROLLOFF"): the draw hook
 * shows the whole text, as an entry's long title (xpp_menu_long_titles). Label index (0: free) and its text. */
enum { DYN_LONG = 8 };
static unsigned short dyn_long_index[DYN_LONG];
static const char *dyn_long_text[DYN_LONG];
static const char *dyn_long_label(unsigned int index)
{
    unsigned int k;
    for (k = 0; k < DYN_LONG; ++k)
        if (dyn_long_index[k] == index) return dyn_long_text[k];
    return 0;
}
static void dyn_long_note(unsigned int index, const char *text)
{
    unsigned int k, n = 0, spare = DYN_LONG;
    while (text[n] && n < XPP_MENU_LABEL) ++n;
    for (k = 0; k < DYN_LONG; ++k) {
        if (dyn_long_index[k] == index) { dyn_long_index[k] = 0; spare = k; }
        else if (!dyn_long_index[k] && spare == DYN_LONG) spare = k;
    }
    if (n >= XPP_MENU_LABEL && spare < DYN_LONG) { dyn_long_index[spare] = (unsigned short)index; dyn_long_text[spare] = text; }
}
/* Slot's label: its text record, and the tagged copy on a page with item rows. */
static void dyn_label(unsigned int slot, const char *text)
{
    dyn_labels[slot].text = nonempty(text);
    if (!dyn_label_slot[slot]) return;
    copy_label(labels[XPP_MENU_ENTRIES + dyn_label_slot[slot] - 1u], dyn_labels[slot].text);
    dyn_long_note(XPP_MENU_ENTRIES + dyn_label_slot[slot] - 1u, dyn_labels[slot].text);
    FM_Menu_dynamicResources[slot].words[1] = TAG | (XPP_MENU_ENTRIES + dyn_label_slot[slot] - 1u);
}

static void dyn_texts(unsigned int d)
{
    unsigned int i, slot;
    const struct xpp_menu_dynamic *page = dyn(d);
    dyn_titles[d].text = nonempty(page->title ? page->title() : 0);
    for (i = 0; i < dyn_count[d]; ++i) {
        slot = dyn_first[d] + i;
        if (dyn_live[slot]) {               /* an item row: its value is its popup's current row (stock draws it) */
            dyn_label(slot, dyn_item_label(dyn_live[slot]));
            continue;
        }
        dyn_label(slot, page->label ? page->label(i) : 0);
        if (xpp_menu_dynamic_values[slot].rows) {
            unsigned int icon = page->value_icon ? page->value_icon(i) : 0;
            dyn_values[slot].text = nonempty(page->value(i));
            /* word 1 is the list's value: an icon ID there draws stock's value pictogram (the FILM SIMULATION row's) */
            FM_Menu_dynamicValueResources[slot].words[1] = icon >> 24 == 0xff ? icon : (unsigned int)&dyn_values[slot];
        }
    }
}

/* Slot's item row: its popup table's rows and records from the item's choices (labels copied as an entry's are). 1 when
 * the row is the item's, 0 when the item does not fit the slot's reserve (the row is then the page's own). */
static int dyn_item_build(unsigned int d, unsigned int slot, const struct xpp_menu_item *owned)
{
    unsigned int n = owned ? choices_count(owned) : 0, base = dyn_choice_base[slot], v, label;
    struct menu_row *rows = &xpp_menu_value_rows[entries + base];
    dyn_live[slot] = 0;
    if (!n || dyn_item_reserve(owned) > dyn_choice_reserve[slot]) return 0;
    for (v = 0; v < n; ++v) {
        label = XPP_MENU_ENTRIES + base + v;
        copy_label(labels[label], owned->dynamic_choices ? owned->dynamic_choices->label(owned, v) : owned->choice_labels[v]);
        rows[v] = (struct menu_row){ v, 0 };
        setup_option_resources[base + v] = (struct menu_resource){{ 0, TAG | label, TAG | label, 0, 0, 0 }};
    }
    rows[n] = (struct menu_row){ROW_END, 0};
    dyn_choice_count[slot] = (unsigned char)n;
    xpp_menu_dynamic_values[slot] = XPP_MENU_TABLE(XPP_MENU_IQ, (unsigned short)(DYN_PROPERTY + slot), 8,
        (unsigned int)&xpp_menu_dynamic_tables[d], rows, &setup_option_resources[base], DYN_VALUE_ID + slot,
        XPP_IMAGE_OPTION_KIND, XPP_IMAGE_OPTION_FLAGS);
    dyn_live[slot] = owned;
    return 1;
}

/* Build page d's rows from its callbacks, its parent the table it opens from. */
static void dyn_build(unsigned int d, unsigned int parent)
{
    const struct xpp_menu_dynamic *page = dyn(d);
    unsigned int n = page->count ? page->count() : 0, i, slot;
    struct menu_row *rows = &FM_Menu_dynamicRows[dyn_row_base(d)];
    if (n > page->capacity) n = page->capacity;
    for (i = 0; i < n; ++i) {
        const char *value;
        slot = dyn_first[d] + i;
        dyn_labels[slot] = (struct xpp_menu_text){ XPP_MENU_TEXT_MAGIC, " " };
        dyn_values[slot] = (struct xpp_menu_text){ XPP_MENU_TEXT_MAGIC, " " };
        FM_Menu_dynamicResources[slot] = recmenu_image_resources[0];
        FM_Menu_dynamicResources[slot].words[0] = (unsigned int)&dyn_titles[d];
        FM_Menu_dynamicResources[slot].words[1] = (unsigned int)&dyn_labels[slot];
        rows[i] = (struct menu_row){ DYN_KEY + slot, (unsigned int)&xpp_menu_dynamic_values[slot] };
        if (dyn_choice_reserve[slot] && dyn_item_build(d, slot, dyn_page_item(page, i))) continue;
        dyn_live[slot] = 0;
        value = page->value ? page->value(i) : 0;
        FM_Menu_dynamicValueResources[slot] = (struct menu_resource){{ 0, (unsigned int)&dyn_values[slot],
                                                             (unsigned int)&dyn_values[slot], 0, 0, 0 }};
        xpp_menu_dynamic_values[slot] = XPP_MENU_TABLE(XPP_MENU_IQ, (unsigned short)(DYN_PROPERTY + slot), 8,
            (unsigned int)&xpp_menu_dynamic_tables[d], value ? dyn_one_row : 0, value ? &FM_Menu_dynamicValueResources[slot] : 0,
            DYN_VALUE_ID + slot, XPP_IMAGE_OPTION_KIND, XPP_IMAGE_OPTION_FLAGS);
    }
    rows[n] = (struct menu_row){ROW_END, 0};
    dyn_count[d] = n;
    xpp_menu_dynamic_tables[d].parent = parent;
    dyn_built[d] = 1;
    dyn_texts(d);
    i = page->initial ? page->initial() : 0;
    dyn_initial[d] = (int)(i < n ? i : 0);
}

static int dyn_of_table(unsigned int table)
{
    unsigned int d;
    for (d = 0; d < dyn_pages; ++d) if (table == (unsigned int)&xpp_menu_dynamic_tables[d]) return (int)d;
    return -1;
}
static int dyn_slot_of_property(unsigned int property)
{
    return dyn_pages && property >= DYN_PROPERTY && property < DYN_PROPERTY + DYN_ROWS ? (int)(property - DYN_PROPERTY) : -1;
}
static int dyn_slot_of_key(unsigned int key)
{
    return dyn_pages && key >= DYN_KEY && key < DYN_KEY + DYN_ROWS ? (int)(key - DYN_KEY) : -1;
}
static int dyn_page_of_slot(int slot, unsigned int *row)
{
    unsigned int d;
    for (d = 0; slot >= 0 && d < dyn_pages; ++d)
        if ((unsigned int)slot >= dyn_first[d] && (unsigned int)slot < dyn_first[d] + dyn_count[d]) {
            *row = (unsigned int)slot - dyn_first[d];
            return (int)d;
        }
    return -1;
}
/* slot when it is a built item row of its page (xpp_menu_dynamic .item), else -1. */
static int dyn_item_slot(int slot)
{
    unsigned int row;
    return slot >= 0 && slot < DYN_ROWS && dyn_live[slot] && dyn_page_of_slot(slot, &row) >= 0 ? slot : -1;
}
/* The item row whose value popup is the node's open table, else -1. */
static int dyn_open_item(void)
{
    unsigned int table = *(volatile unsigned int *)menu_node;
    if (!ready || !dyn_pages) return -1;
    return dyn_item_slot(table_index(table, xpp_menu_dynamic_values, DYN_ROWS));
}
static unsigned int dyn_item_get(int slot) { return item_get(dyn_live[slot], dyn_choice_count[slot]); }
static void dyn_item_set(int slot, unsigned int v) { item_set(dyn_live[slot], dyn_choice_count[slot], v); }

int xpp_menu_dynamic_open(unsigned int *row)
{
    int d;
    if (!ready || !dyn_pages || ui_mode != MODE_REC || !menu_open) return -1;
    d = dyn_of_table(*(volatile unsigned int *)menu_node);
    if (d >= 0 && row) *row = ((volatile unsigned int *)menu_node)[2];
    return d;
}

int xpp_menu_dynamic_in_use(unsigned int d)
{
    unsigned int table, depth;
    int p, option;
    if (!ready || d >= dyn_pages || ui_mode != MODE_REC || !menu_open) return 0;
    table = *(volatile unsigned int *)menu_node;
    option = table_index(table, xpp_menu_dynamic_values, DYN_ROWS);
    if (dyn_item_slot(option) >= 0) table = xpp_menu_dynamic_values[option].parent;
    for (depth = 0; depth < DYN_PAGES + 1 && (p = dyn_of_table(table)) >= 0; ++depth) {
        if ((unsigned int)p == d) return 1;
        table = xpp_menu_dynamic_tables[p].parent;
    }
    return 0;
}

/* Build page d again from its callbacks while it is the open table (its row count may grow or shrink; the cursor is
 * kept on a row). 0 when d is not built, or is open below another page (its rows stay as they were). */
int xpp_menu_dynamic_rebuild(unsigned int d)
{
    unsigned int row = 0;
    int open;
    if (!ready || d >= dyn_pages || !dyn_built[d]) return 0;
    open = xpp_menu_dynamic_open(&row);
    if (open != (int)d && xpp_menu_dynamic_in_use(d)) return 0;
    dyn_build(d, xpp_menu_dynamic_tables[d].parent);
    dyn_initial[d] = -1;
    if (open == (int)d) {
        volatile unsigned int *node = (volatile unsigned int *)menu_node;
        if (dyn_count[d] && row >= dyn_count[d]) node[2] = dyn_count[d] - 1;
#ifdef FM_XT20_STOCK_MENU
        /* The live node caches the count and row states from the time it
         * opened. Keep native cursor moves and Focal's visible map in sync. */
        if (node[6] != dyn_count[d]) {
            const struct xpp_menu_dynamic *page = dyn(d);
            volatile unsigned char *states = (volatile unsigned char *)menu_node + 32;
            for (row = 0; row < dyn_count[d]; ++row)
                states[row] = page->grey && page->grey(row) ? 2 : 0;
            node[6] = dyn_count[d];
            if (xpp_menu_labels_changed) xpp_menu_labels_changed();
        }
#endif
    }
    return 1;
}

void xpp_menu_dynamic_refresh(void)
{
    unsigned int d;
    for (d = 0; ready && d < dyn_pages; ++d) if (dyn_built[d]) dyn_texts(d);
}

/* Push page d from the row `row` of the open table (its child is swapped for the page until the next key press;
 * stock's RIGHT/MENU/OK handler pushes the row's child). 0 when it cannot open. */
static int dyn_push(unsigned int d, struct menu_row *row, unsigned int parent)
{
    if (d >= dyn_pages || !row) return 0;
    dyn_build(d, parent);
    if (!dyn_count[d]) return 0;
    dyn_swapped = row;
    dyn_swapped_child = row->child;
    row->child = (unsigned int)&xpp_menu_dynamic_tables[d];
    ++xpp_menu_dynamic_counts[0];
    return 1;
}
/* A stock table (a stock list row's child) pushed the same way (XPP_MENU_DYN_OPEN_TABLE). */
const void *volatile xpp_menu_dynamic_table;
static int dyn_push_table(struct menu_row *row)
{
    const void *table = xpp_menu_dynamic_table;
    xpp_menu_dynamic_table = 0;
    if (!row || !table) return 0;
    dyn_swapped = row;
    dyn_swapped_child = row->child;
    row->child = (unsigned int)table;
    ++xpp_menu_dynamic_counts[0];
    return 1;
}
static void dyn_restore(void)
{
    if (dyn_swapped) dyn_swapped->child = dyn_swapped_child;
    dyn_swapped = 0;
}

#ifdef XPP_MENU_STICK_EVENTS
/* X-E3 1.32's scanner translation sends distinct focus-stick UI events.
 * Use the shared directions for callbacks and keep the original stock event
 * unless a mod action consumes or explicitly reroutes the press. */
static unsigned int xe3_stick_direction(unsigned int key)
{
    switch (key) {
    case XPP_MENU_STICK_UP: return 2;
    case XPP_MENU_STICK_RIGHT: return 5;
    case XPP_MENU_STICK_DOWN: return 3;
    case XPP_MENU_STICK_LEFT: return 4;
    default: return key;
    }
}
#endif

/* A press on a dynamic page: -1 not ours, else 1 consume, 0 pass (*code maybe rewritten); *route its repeats and
 * release. */
static int dyn_press(unsigned int *code, unsigned int key, struct key_route *route)
{
    unsigned int row = 0;
    int d, answer;
    d = xpp_menu_dynamic_open(&row);
    if (d < 0) return -1;
    if (key != 1 && key != 5 && !(key < 32 && (dyn(d)->keys >> key & 1))) return -1;
    /* an item row: MENU/OK and RIGHT go to stock, which opens the row's value popup as on an engine page's item row */
    if ((key == 1 || key == 5) && row < dyn_count[d] && dyn_item_slot((int)(dyn_first[d] + row)) >= 0) return -1;
    answer = row < dyn_count[d] && dyn(d)->activate ? dyn(d)->activate(row, key) : XPP_MENU_DYN_CONSUME;
    ++xpp_menu_dynamic_counts[1];
    if (answer >= XPP_MENU_DYN_OPEN(0) && answer < XPP_MENU_DYN_OPEN(DYN_PAGES)) {
        if (dyn_push((unsigned int)(answer - XPP_MENU_DYN_OPEN(0)), &FM_Menu_dynamicRows[dyn_row_base((unsigned int)d) + row],
                     (unsigned int)&xpp_menu_dynamic_tables[d])) return route_to(code, route, 5);   /* RIGHT pushes the row's child */
        answer = XPP_MENU_DYN_CONSUME;
    }
    if (answer == XPP_MENU_DYN_OPEN_TABLE) {
        if (dyn_push_table(&FM_Menu_dynamicRows[dyn_row_base((unsigned int)d) + row])) return route_to(code, route, 5);
        answer = XPP_MENU_DYN_CONSUME;
    }
    if (answer == XPP_MENU_DYN_STOCK && (key == 1 || key == 5)) answer = XPP_MENU_DYN_CONSUME;
    if (answer == XPP_MENU_DYN_STOCK) return -1;    /* the usual key step (BACK becomes LEFT) */
    if (answer == XPP_MENU_DYN_UP || answer == XPP_MENU_DYN_EXIT) {
        ++xpp_menu_dynamic_counts[answer == XPP_MENU_DYN_UP ? 2 : 3];
        /* EXIT: stock's BACK closes the menu only from the I.Q. list (on an I.Q. page it does nothing; emulator
         * 2026-11-10), so this key pops (LEFT) and post.c sends one BACK per remaining level after it, one at a time
         * and each only after the menu moved (xpp_menu_exit_table): each pops a page (the key step turns BACK on a
         * page into LEFT) and the last closes the menu from the list. */
        if (answer == XPP_MENU_DYN_EXIT) {
            unsigned int depth = 0, table = *(volatile unsigned int *)menu_node;
            int p;
            while (depth < DYN_PAGES && (p = dyn_of_table(table)) >= 0) { ++depth; table = xpp_menu_dynamic_tables[p].parent; }
            (void)xpp_menu_post_exit(depth);
        }
        return route_to(code, route, 4);
    }
    route->repeat = route->release = ROUTE_CONSUME;
    return 1;
}
#endif

/* The item (or page) whose row the cursor is on in a list or page the engine adds rows to,
 * or 0: the open table is word 0 of the menu state block, the cursor row word 2. */
#if defined(XPP_MENU_LAYOUT) || defined(XPP_MENU_DYNAMIC)
/* The row key under the cursor on a stock list, a static page or a dynamic page. */
static unsigned int cursor_key(void)
{
    unsigned int table = ((volatile unsigned int *)menu_node)[0];
    unsigned int row = ((volatile unsigned int *)menu_node)[2];
    const struct menu_row *rows = 0;
    unsigned int count = 0, l, p, e;
    for (l = 1; l <= ENGINE_LISTS && !rows; ++l)
        if (list_of(l) && table == (unsigned int)list_of(l)->table)
            rows = list_of(l)->rows, count = list_room(l) + list_of(l)->stock_rows;
    if (!rows && custom_save_list() && table == (unsigned int)custom_save_list()->table)
        rows = custom_save_list()->rows, count = XPP_MENU_ENTRIES + custom_save_list()->stock_rows;
    for (p = 0; p < page_count && !rows; ++p)
#ifdef XPP_MENU_IQ_PAGES
        if (table == (unsigned int)&xpp_menu_pages[p]) rows = PAGE_ROW_RECORDS(p), count = PAGE_CAPACITY(p);
#else
        if (table == (unsigned int)&xpp_menu_pages[p]) rows = PAGE_ROW_RECORDS(p), count = page_rows_of[p];
#endif
#ifdef FM_XT20_STOCK_MENU
    if (!rows && table == (unsigned int)&xpp_menu_my_menu_table)
        rows = xpp_menu_my_menu_rows, count = xpp_menu_my_menu_row_count();
#endif
#ifdef XPP_MENU_DYNAMIC
    for (p = 0; p < dyn_pages && !rows; ++p)
        if (table == (unsigned int)&xpp_menu_dynamic_tables[p]) rows = &FM_Menu_dynamicRows[dyn_row_base(p)], count = dyn_count[p];
#endif
    if (!rows || row >= count) return ROW_END;
    for (e = 0; e <= row; ++e)
        if (rows[e].key == ROW_END) return ROW_END;
    return rows[row].key;
}

static const struct xpp_menu_item *cursor_item(void)
{
    unsigned int key = cursor_key(), e, p;
    if (key == ROW_END) return 0;
    for (e = xpp_entries; e < entries; ++e)
        if (key == entry_item(e)) return item(e);
    for (p = 0; p < page_count; ++p)
        if (key == PAGE_ITEM + p) return pages[p];
    return 0;
}
#else
static const struct xpp_menu_item *cursor_item(void)
{
    unsigned int table = ((volatile unsigned int *)menu_node)[0];
    unsigned int row = ((volatile unsigned int *)menu_node)[2];
    const struct menu_row *rows = 0;
    unsigned int count = 0, l, p, e, key;
    for (l = 1; l <= ENGINE_LISTS && !rows; ++l)
        if (list_of(l) && table == (unsigned int)list_of(l)->table)
            rows = list_of(l)->rows, count = list_room(l) + list_of(l)->stock_rows;
    if (!rows && custom_save_list() && table == (unsigned int)custom_save_list()->table)
        rows = custom_save_list()->rows, count = XPP_MENU_ENTRIES + custom_save_list()->stock_rows;
    for (p = 0; p < page_count && !rows; ++p)
        if (table == (unsigned int)&xpp_menu_pages[p]) rows = PAGE_ROW_RECORDS(p), count = page_rows_of[p];
#ifdef FM_XT20_STOCK_MENU
    if (!rows && table == (unsigned int)&xpp_menu_my_menu_table)
        rows = xpp_menu_my_menu_rows, count = xpp_menu_my_menu_row_count();
#endif
    if (!rows || row >= count) return 0;
    for (e = 0; e <= row; ++e)          /* the row must exist: no end marker before it */
        if (rows[e].key == ROW_END) return 0;
    key = rows[row].key;
    for (e = xpp_entries; e < entries; ++e)
        if (key == entry_item(e)) return item(e);
    for (p = 0; p < page_count; ++p)
        if (key == PAGE_ITEM + p) return pages[p];
    return 0;
}
#endif
#ifdef XPP_MENU_DYNAMIC
/* The item whose row the cursor is on (ui task; 0 for a stock row, a dynamic row or no list). */
const struct xpp_menu_item *xpp_menu_cursor_item(void) { return cursor_item(); }
#endif

/* MENU/OK on a row of an open value list whose catalog keeps the list open (keep_open): commit
 * the row, which may change the catalog's rows, then show the list again with the cursor on
 * the first row that does not keep it open. Returns 1 when the press was consumed. */
static int keep_open_press(void)
{
    int e = open_entry();
    const struct xpp_menu_item *owned;
    const struct xpp_menu_choices *catalog;
    unsigned int row = ((volatile unsigned int *)menu_node)[2], count, target;
    if (!xpp_menu_stock_resync || e < 0 || !is_item((unsigned int)e)) return 0;
    if (*(volatile unsigned int *)menu_node != (unsigned int)&xpp_menu_setup_options[e]) return 0;
    owned = item((unsigned int)e);
    catalog = owned->dynamic_choices;
    if (!catalog || !catalog->keep_open || row >= count_of((unsigned int)e) ||
        (catalog->allowed && !catalog->allowed(owned, row)) || !catalog->keep_open(owned, row))
        return 0;
    if (catalog->commit) catalog->commit(owned, row);
    count = count_of((unsigned int)e);
    for (target = 0; target + 1 < count && catalog->keep_open(owned, target); ++target) {}
    if (count && (!catalog->allowed || catalog->allowed(owned, target))) catalog->apply(owned, target);
    xpp_menu_stock_resync();
    x70_menu_redraw();
    return 1;
}

/* Debug: activate calls, and the keys they consumed and rewrote. */
volatile unsigned int xpp_menu_activate_counts[3];
#ifdef XPP_MENU_LAYOUT
/* Debug/tests: MENU/OK and RIGHT presses consumed on placeholder rows. */
volatile unsigned int xpp_menu_placeholder_keys;
#endif

#ifdef XPP_MENU_REC_MENU_OPEN
/* Target-header switch (x100f-212): this body runs its REC menu (the I.Q. list and its option
 * popups) in ui mode REC, not SETUP_REC. Emulator, 2026-11-09 (fujimod 4f1e0a9e, camera test E): ui_mode
 * reads 3 on the REC screen, the Q screen, the I.Q. list and a row's popup, and 5 only on the
 * SET UP tab; the target's menu_open byte reads 1 with the list, the popup and Q up and 0 on the
 * REC screen. The menu node keeps its last table after the menu closes, so menu_open, and the
 * open table being one this engine serves (a list, a page or an entry's option popup, never the Q
 * screen or an Fn chooser), tell a list page from the REC screen. */
extern volatile unsigned char menu_open;
int xpp_menu_list_up(void)
{
    unsigned int mode = ui_mode, table, l, e;
    if (mode == MODE_SETUP_REC || mode == MODE_SETUP_PLAY) return 1;
    if (!menu_open || !ready) return 0;
    table = *(volatile unsigned int *)menu_node;
#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
    if (mode == MODE_PLAY)
        return table == (unsigned int)list_of(XPP_MENU_SETUP_RAW_CONVERSION)->table;
#endif
    if (mode != MODE_REC) return 0;
#ifdef FM_XT20_STOCK_MENU
    if (table == (unsigned int)&xpp_menu_my_menu_table) return 1;
#endif
    for (l = 1; l <= ENGINE_LISTS; ++l)
        if (list_of(l) && table == (unsigned int)list_of(l)->table) return 1;
    for (e = 0; e < page_count; ++e)
        if (table == (unsigned int)&xpp_menu_pages[e]) return 1;
    for (e = 0; e < entries; ++e)
        if (table == (unsigned int)&xpp_menu_setup_options[e]) return 1;
#ifdef XPP_MENU_DYNAMIC
    if (dyn_of_table(table) >= 0 || dyn_open_item() >= 0) return 1;   /* a dynamic page, or an item row's popup */
#endif
    return 0;
}
#endif

#if defined(XPP_MENU_IQ_PAGES) || defined(XPP_MENU_DYNAMIC)
#ifndef XPP_MENU_REC_MENU_OPEN
#error "I.Q. and dynamic pages need XPP_MENU_REC_MENU_OPEN (the REC menu's open byte)"
#endif
/* Debug/tests: DISP/BACK presses turned into LEFT on a native mod page. */
volatile unsigned int xpp_menu_page_backs;
/* DISP/BACK on an engine page of the I.Q. list (the page itself, not a row's popup): the REC menu's
 * BACK handler (0x13f78f4) exits the whole menu from a list below the tab level (op 2), as it does from
 * the I.Q. list; the X70 returns to the parent list. The key becomes LEFT, whose stock handler
 * (0x13f08a8) pops the page to its parent (op 0x17), as stock does for a sub-list. Its repeats and
 * release follow the press. Writes only *code. */
/* Whether the node's open table is an engine page of the I.Q. list, or with XPP_MENU_AFMF of the AF/MF tab (not one
 * of its rows' popups): the REC menu runs both tabs' sub-lists alike. */
static unsigned int iq_page_key(void)     /* that page's index key (its tab's: 0x32 I.Q., 0x33 AF/MF), else 0 */
{
    unsigned int table = *(volatile unsigned int *)menu_node;
#ifdef XPP_MENU_IQ_PAGES
    unsigned int p;
    for (p = 0; p < page_count; ++p)
        if (table == (unsigned int)&xpp_menu_pages[p] && rec_tab_list(page_list[p])) return page_menu(p) & 0xff;
#endif
#ifdef XPP_MENU_DYNAMIC
    if (dyn_of_table(table) >= 0) return XPP_MENU_IQ & 0xff;
#endif
    return 0;
}
static int iq_page_open(void) { return iq_page_key() != 0; }
/* Whether the node's open table is an engine page opened from MY MENU (a REC tab in REC): stock's REC BACK would
 * exit the whole menu from it, as from an I.Q. page. */
static int my_menu_page_open(void)
{
#if defined(XPP_MENU_IQ_PAGES) && defined(FM_XT20_STOCK_MENU)
    unsigned int table = *(volatile unsigned int *)menu_node, p;
    for (p = 0; p < page_count; ++p)
        if (table == (unsigned int)&xpp_menu_pages[p])
            return xpp_menu_pages[p].parent == (unsigned int)&xpp_menu_my_menu_table;
#endif
    return 0;
}

/* A DISP/BACK press: 1 on an engine list page (*code is now LEFT, its repeats are taken and its release goes on as
 * LEFT's), else 0. */
static int engine_page_open(void);
static int page_back(unsigned int *code, struct key_route *route)
{
    if (!ready || !xpp_menu_context_open(ui_mode, menu_open)) return 0;
    if (ui_mode == MODE_REC ? !iq_page_open() && !my_menu_page_open() : !engine_page_open()) return 0;
    ++xpp_menu_page_backs;
    (void)route_to(code, route, 4);
    return 1;
}

/* UP/DOWN at the edge of an engine I.Q. page. A page carries the I.Q. list's index 0x32 (its screen), and the REC
 * menu's UP and DOWN handlers (0x13eff58, 0x13f04a8) read a property-6 table whose index key is a tab's (0x32 I.Q.
 * when MY MENU is empty, 0x36..0x39) with the cursor on its first (last) selectable row (0x1367228 / 0x13672c8 against
 * the row key) as that tab's edge: they change tab (UP: I.Q. -> SET-UP) instead of posting the cursor step. Stock's
 * sub-lists have keys of their own, so the step (0x13658a8) wraps there; the X70's lists wrap too. On the edge row the
 * cursor goes one past the last row (node +0x18 rows, its row key the end marker) before the key goes on: the handler
 * then posts the step, which lands on the last (first) selectable row as a wrap. Press and repeat alike. If stock
 * did not take the key, the next event puts the row back. The same on a SET-UP section whose neighbor section is a
 * lib/menu row (setup_edge_ours). Writes only the node's cursor row. */
volatile unsigned int xpp_menu_edge_wraps;
static unsigned int edge_row, edge_set;
static int row_selectable(unsigned int r)
{
    unsigned char state = ((volatile unsigned char *)menu_node)[32 + r];   /* stock skips states 2 and 3 */
    return state < 2 || state > 3;
}

/* Focalized UI follows the same row states stock's menu uses. Keep the node
 * layout here, beside row_selectable, so consumers do not infer screen
 * positions from raw table indices. State 2 is visible and disabled; state 3
 * is omitted from the visible list. */
const void *xpp_menu_current_table(void)
{
    return menu_open ? *(const void *volatile *)menu_node : 0;
}

int xpp_menu_quick_screen_open(void)
{
    return menu_open && ((const volatile unsigned int *)menu_node)[1] == QUICK_SCREEN_ID;
}

unsigned int xpp_menu_current_raw_row_count(void)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    return menu_open && node[0] ? node[6] : 0;
}

int xpp_menu_current_row_visible(unsigned int raw_row)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    if (!menu_open || !node[0] || raw_row >= node[6]) return 0;
    return ((volatile unsigned char *)menu_node)[32 + raw_row] != 3;
}

int xpp_menu_current_row_selectable(unsigned int raw_row)
{
    return xpp_menu_current_row_visible(raw_row) && row_selectable(raw_row);
}

unsigned int xpp_menu_current_visible_row_count(void)
{
    unsigned int raw_rows = xpp_menu_current_raw_row_count(), row, visible = 0;
    for (row = 0; row < raw_rows; ++row)
        visible += xpp_menu_current_row_visible(row) != 0;
    return visible;
}

unsigned int xpp_menu_current_visible_row(unsigned int visible_row)
{
    unsigned int raw_rows = xpp_menu_current_raw_row_count(), row, visible = 0;
    for (row = 0; row < raw_rows; ++row) {
        if (!xpp_menu_current_row_visible(row)) continue;
        if (visible == visible_row) return row;
        ++visible;
    }
    return ~0u;
}

unsigned int xpp_menu_current_visible_cursor(void)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    unsigned int raw_rows = xpp_menu_current_raw_row_count(), row, visible = 0;
    if (!raw_rows || node[2] >= raw_rows ||
        !xpp_menu_current_row_visible(node[2])) return ~0u;
    for (row = 0; row < node[2]; ++row)
        visible += xpp_menu_current_row_visible(row) != 0;
    return visible;
}

/* Focus stock's open menu on raw_row (visible index visible_row) by writing
 * only the node fields stock's own cursor step changes: physical row (+8),
 * visible row (+12) and visible scroll origin (+20). The scroll origin follows
 * the step from the current row: a row already on the page leaves the window,
 * one beyond its edge lands on the page's first or last row. The node's table,
 * key, counts and row states stay stock's; callers verify the row read back. */
int xpp_menu_focus_row(unsigned int raw_row, unsigned int visible_row)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    const struct menu_table *table = (const struct menu_table *)node[0];
    unsigned int page, top, cur;
    if (!xpp_menu_context_open(ui_mode, menu_open) || !table || !table->rows_per_page ||
        raw_row >= node[6] || !xpp_menu_current_row_selectable(raw_row) ||
        xpp_menu_current_visible_row(visible_row) != raw_row)
        return 0;
    page = table->rows_per_page;
    top = node[5];
    cur = xpp_menu_current_visible_cursor();
    if (node[6] < page) {
        top = 0;
    } else if (cur == ~0u || visible_row > cur) {
        /* DOWN: the step before this one left the page where it was while the
         * row stayed on it, and moved the page edge when the row passed it. */
        if (visible_row < top || visible_row > top + page - 1u)
            top = visible_row < page ? 0 : visible_row - page + 1u;
    } else if (visible_row < cur) {
        /* UP: the step kept the page while the row stayed on it, put an upper
         * row on top, and otherwise showed the last page. */
        if (visible_row < top)
            top = visible_row;
        else if (visible_row > top + page - 1u)
            top = node[4] > page ? node[4] - page : 0;
    }
    node[2] = raw_row;
    node[3] = visible_row;
    node[5] = top;
    return 1;
}

int xpp_menu_visible_row_selectable(unsigned int visible_row)
{
    const unsigned int raw = xpp_menu_current_visible_row(visible_row);
    return raw != ~0u && xpp_menu_current_row_selectable(raw);
}

int xpp_menu_focus_beside(unsigned int choice)
{
    const unsigned int rows = xpp_menu_current_visible_row_count();
    const unsigned int at = xpp_menu_current_visible_cursor();
    unsigned int near = choice;
    if (choice >= rows || at == choice) return 0;
    while (near--)
        if (xpp_menu_visible_row_selectable(near))
            return at == near || xpp_menu_focus_row(xpp_menu_current_visible_row(near), near);
    for (near = choice + 1u; near < rows; ++near)
        if (xpp_menu_visible_row_selectable(near))
            return at == near || xpp_menu_focus_row(xpp_menu_current_visible_row(near), near);
    return 0;
}

/* SET-UP: at a section sub-list's edge stock's op-5/4 step (0x1363e48) pops to the section list, steps its cursor and
 * pushes that row's child, so the section next to a lib/menu row (QUICK START, MENU THEME: popup rows) opened the
 * row's option table as a section (emulator: SAVE DATA SET-UP, UP on its first row). 1 when the open table is a
 * section's and the section the key would cross to (wrapping, skipping placeholders) is a lib/menu row. */
static int setup_edge_ours(unsigned int key)
{
#ifdef XPP_MENU_LAYOUT
    const struct menu_row *rows = xpp_menu_entries_setup_root_rows;
    unsigned int table = *(volatile unsigned int *)menu_node, n, r, step, i;
    if (ui_mode != MODE_SETUP_REC && ui_mode != MODE_SETUP_PLAY) return 0;
    for (n = 0; rows[n].key != ROW_END; ++n) {}
    for (r = 0; r < n && rows[r].child != table; ++r) {}
    for (step = 1; r < n && step < n; ++step) {
        i = key == 2 ? (r + n - step) % n : (r + step) % n;
        if (rows[i].child && ((const struct menu_table *)rows[i].child)->property == PLACEHOLDER_PROPERTY) continue;
        return rows[i].key >= 0x800;                /* stock item keys are below 0x800 */
    }
    return 0;
#else
    (void)key;
    return 0;
#endif
}
static unsigned int active_engine_page_key(void)
{
    unsigned int p, table = *(volatile unsigned int *)menu_node;
    for (p = 0; p < page_count; ++p)
#ifdef XPP_MENU_IQ_PAGES
        if (table == (unsigned int)&xpp_menu_pages[p]) return page_menu(p) & 0xff;
#else
        if (table == (unsigned int)&xpp_menu_pages[p]) return PAGE_KEY;
#endif
    return 0;
}
static int engine_page_open(void) { return active_engine_page_key() != 0; }
static void edge_wrap(unsigned int key)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    unsigned int rows = node[6], row = node[2], r;
    if ((key != 2 && key != 3) || !ready || !xpp_menu_context_open(ui_mode, menu_open) || row >= rows) return;
    if (!(ui_mode == MODE_REC ? iq_page_open() : engine_page_open() || setup_edge_ours(key))) return;
    if (key == 2) for (r = 0; r < rows && !row_selectable(r); ++r) {}
    else for (r = rows - 1; r > 0 && !row_selectable(r); --r) {}
    if (r != row) return;
    if (ui_mode != MODE_REC && key == 3) {
        /* SET-UP's step (0x1363e48) also refuses a DOWN from a row with no row below it (row + 1 >= rows), so
         * DOWN starts one before the first row (-1, its key the word before the rows: checked not to be the last
         * row's); the step wraps from there to the first selectable row. */
        const struct menu_row *list = ((const struct menu_table *)node[0])->rows;
        if (!list || list[-1].key == list[row].key) return;
        r = ~0u;
    } else r = rows;
    edge_row = row;
    edge_set = 1;
    node[2] = r;
    ++xpp_menu_edge_wraps;
}
static void edge_restore(void)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    if (!edge_set) return;
    edge_set = 0;
    if (node[2] >= node[6]) node[2] = edge_row;
}
#endif

/* The open table's cursor row entry, for an item's open (a list or a static page). */
static struct menu_row *open_row(void)
{
    unsigned int table = ((volatile unsigned int *)menu_node)[0];
    unsigned int row = ((volatile unsigned int *)menu_node)[2], l, p, k;
    struct menu_row *rows = 0;
    for (l = 1; l <= ENGINE_LISTS && !rows; ++l)
        if (list_of(l) && table == (unsigned int)list_of(l)->table) rows = list_of(l)->rows;
    if (!rows && custom_save_list() && table == (unsigned int)custom_save_list()->table) rows = custom_save_list()->rows;
    for (p = 0; p < page_count && !rows; ++p)
        if (table == (unsigned int)&xpp_menu_pages[p]) rows = PAGE_ROW_RECORDS(p);
#ifdef FM_XT20_STOCK_MENU
    if (!rows && table == (unsigned int)&xpp_menu_my_menu_table) rows = xpp_menu_my_menu_rows;
#endif
    if (!rows) return 0;
    for (k = 0; k <= row; ++k) if (rows[k].key == ROW_END) return 0;
    return &rows[row];
}

#if defined(XPP_MENU_DYNAMIC) && defined(XPP_MENU_ROW_HIDE)
/* A registered stock row can open a dynamic page using stock's RIGHT path: 1. -1: its opener did all there was to do. */
static int dyn_open_stock_row(unsigned int *code, struct key_route *route)
{
    const struct xpp_menu_row_rule *rule;
    struct menu_row *row;
    unsigned int table;
    int answer;
    if (ui_mode != MODE_REC) return 0;
    row = open_row();
    if (!row) return 0;
    table = *(volatile unsigned int *)menu_node;
    for (rule = __xpp_menu_rows_start; rule < __xpp_menu_rows_end; ++rule) {
        if (!rule->matches || !rule->open || !rule->matches((const void *)table, row->key)) continue;
        answer = rule->open();
        if (answer == XPP_MENU_DYN_CONSUME) {
            route->repeat = route->release = ROUTE_CONSUME;
            return -1;
        }
        if (answer >= XPP_MENU_DYN_OPEN(0) && answer < XPP_MENU_DYN_OPEN(DYN_PAGES) &&
            dyn_push((unsigned int)(answer - XPP_MENU_DYN_OPEN(0)), row, table)) {
            (void)route_to(code, route, 5);
            return 1;
        }
    }
    return 0;
}
#endif

/* A key press for the key step: 1 consume, 0 pass (*code may have been rewritten); *route says what its repeats and
 * release become (left ROUTE_SAME: unchanged). */
#ifdef XPP_MENU_DYNAMIC
static void dyn_cancel_popup(void);
#endif

int xpp_menu_stock_row_has_opener(const void *table, unsigned int key)
{
#if defined(XPP_MENU_DYNAMIC) && defined(XPP_MENU_ROW_HIDE)
    const struct xpp_menu_row_rule *rule;
    for (rule = __xpp_menu_rows_start; rule < __xpp_menu_rows_end; ++rule)
        if (rule->matches && rule->matches(table, key)) return 1;
#else
    (void)table;
    (void)key;
#endif
    return 0;
}

static int key_press(unsigned int *code, unsigned int phase, struct key_route *route)
{
    unsigned int key = *code;
    const struct xpp_menu_item *owned;
    int answer;
    restore_caption_child();
#ifdef XPP_MENU_DYNAMIC
    {
        unsigned int direction = key;
        int taken;
#ifdef XPP_MENU_STICK_EVENTS
        direction = xe3_stick_direction(key);
#endif
        if ((direction == 4 || direction == 9) && ui_mode == MODE_REC && menu_open)
            dyn_cancel_popup();
        taken = dyn_press(code, direction, route);
        if (taken >= 0) return taken;
    }
#endif
#if defined(XPP_MENU_IQ_PAGES) || defined(XPP_MENU_DYNAMIC)
    if (key == 9 && page_back(code, route)) return 0;   /* passed on as LEFT */
#elif defined(XPP_REC_PAGE_INDEX)
    if (key == 9 && ready && ui_mode == MODE_REC && menu_open) {
        int page = table_index(*(volatile unsigned int *)menu_node, xpp_menu_pages, page_count);
        if (page >= 0 && rec_page_is_rec((unsigned int)page)) {
            (void)route_to(code, route, 4);
            return 0;
        }
    }
#endif
    if (!ready || !xpp_menu_context_open(ui_mode, menu_open)) return 0; /* no write elsewhere */
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_SETTINGS_NAMED_DOCUMENTS)
    if (xpp_menu_my_menu_key_press(*(volatile unsigned int *)menu_node, key,
                                   ((volatile unsigned int *)menu_node)[2])) {
        route->repeat = route->release = ROUTE_CONSUME;
        return 1;
    }
#endif
#ifdef XPP_MENU_STICK_EVENTS
    if (key == XPP_MENU_STICK_RIGHT && cursor_item()) key = 5;
#ifdef XPP_MENU_STICK_PUSH_IS_OK
    if (key == XPP_MENU_STICK_PUSH && cursor_item()) key = 1;
#endif
#endif
    if (key != 1 && key != 5) {
#if defined(XPP_MENU_DYNAMIC) && defined(XPP_MENU_ROW_HIDE) && defined(XPP_MENU_STICK_EVENTS)
        if (key == XPP_MENU_STICK_RIGHT) return dyn_open_stock_row(code, route) < 0;
#endif
        return 0;
    }
    (void)phase;
#if defined(FM_XT20_STOCK_MENU) && defined(XPP_MENU_PREVIEW_APPLY_ROW_RETURN)
    if (key == 1) xt20_fn_film_set();
#endif
    if (key == 1 && xpp_menu_stock_fn_committed &&
        *(volatile unsigned int *)menu_node == (unsigned int)setup_func_set_table) {
        unsigned int property = fn_index_property(fn_index());
        if (func_property(property)) fn_commit_slot = property - FUNC_PROPERTY + 1;
    }
    if (key == 1 && keep_open_press()) {          /* the list stays open on its next row */
        route->repeat = route->release = ROUTE_CONSUME;
        return 1;
    }
#ifdef XPP_MENU_LAYOUT
    if (placeholder_key(cursor_key())) {        /* a placeholder row: nothing to open or apply */
        ++xpp_menu_placeholder_keys;
        route->repeat = route->release = ROUTE_CONSUME;
        return 1;
    }
#endif
    owned = cursor_item();
#if defined(XPP_MENU_DYNAMIC) && defined(XPP_MENU_ROW_HIDE)
    if (!owned) {
        const int opened = dyn_open_stock_row(code, route);
        if (opened) return opened < 0;
    }
#endif
    if (!owned) return 0;
    if (owned->heading) {
        route->repeat = route->release = ROUTE_CONSUME;
        return 1;
    }
    if (owned->open_page || owned->page) {
        int page = page_index(owned->open_page ? owned->open_page : owned);
        if (page < 0) {
            route->repeat = route->release = ROUTE_CONSUME;
            return 1;
        }
        page_opener = owned;
        page_context = owned->context;
        page_openers[page] = owned;
        page_contexts[page] = page_context;
#ifdef XPP_MENU_IQ_PAGES
        {
            unsigned int table = *(volatile unsigned int *)menu_node, p, l;
            if (owned->open_page) xpp_menu_pages[page].parent = table;
            page_list[page] = 0;
#ifdef FM_XT20_STOCK_MENU
            if (table == (unsigned int)&xpp_menu_my_menu_table) {
                page_list[page] = xpp_menu_my_menu_home_list_for_key(cursor_key());
                xpp_menu_pages[page].parent = table;
            }
#endif
            for (p = 0; p < page_count; ++p)
                if (table == (unsigned int)&xpp_menu_pages[p]) {
                    page_list[page] = page_list[p];
                    break;
                }
            if (!page_list[page])
                for (l = 1; l <= ENGINE_LISTS; ++l)
                    if (list_of(l) && table == (unsigned int)list_of(l)->table) {
                        page_list[page] = l;
                        break;
                    }
        }
#endif
        preparing_page = 1;
        refresh_page((unsigned int)page);
        preparing_page = 0;
        if (owned->value_resource_fn) {
            struct menu_row *row = open_row();
            if (row) {
                restore_caption_child();
                caption_swapped = row;
                caption_child_saved = row->child;
                caption_parent = *(volatile unsigned int *)menu_node;
                row->child = (unsigned int)&xpp_menu_pages[page];
            }
        }
    } else {
        unsigned int e;
        for (e = xpp_entries; e < entries; ++e)
            if (item(e) == owned && (show_values(e) ||
                (owned->dynamic_choices && !count_of(e) && !action_row(owned)))) {
                route->repeat = route->release = ROUTE_CONSUME;
                return 1;
            }
    }
    if (!row_activates(owned)) return 0;
    ++xpp_menu_activate_counts[0];
    answer = owned->activate(owned, 0x10);
#ifdef XPP_MENU_DYNAMIC
    if (answer >= XPP_MENU_DYN_OPEN(0) && answer < XPP_MENU_DYN_OPEN(DYN_PAGES)) {
        /* the item's row opens dynamic page answer - OPEN(0) (its parent: the open list or page) */
        if (dyn_push((unsigned int)(answer - XPP_MENU_DYN_OPEN(0)), open_row(), *(volatile unsigned int *)menu_node)) {
            answer = -0x100 - 5;   /* RIGHT pushes the row's child: press, repeats, release */
        } else answer = 0;
    }
#endif
    if (answer == -1 && action_row(owned)) answer = 0;  /* nothing to open: consume */
    if (answer == -1) return 0;
    if (answer <= -0x100 && answer >= -0x100 - 63) {
        *code = (unsigned int)(-0x100 - answer);
        route->repeat = route->release = (unsigned char)*code;
        ++xpp_menu_activate_counts[2];
        return 0;
    }
    ++xpp_menu_activate_counts[1];
    route->repeat = route->release = ROUTE_CONSUME;
    return 1;
}

/* The `ui` event step's key filter (post.c's ui_next_event hook), after stock split the key:
 * code is the key (1 MENU/OK, 5 RIGHT), the flags halfword its phase (0 press, 0x400
 * repeat, 0x800 release). A press on a row whose item has .activate calls it once; the
 * repeats and the release follow the press's answer. Returns 1 to consume the event, else
 * 0 (*code may have been rewritten for stock). */
/* Keep each physical input's route, even when activation rewrites it to a smaller stock key.
 * The X-T30 II's stick push (0x42) must not share MENU/OK's held route. */
enum { KEY_CODE_LIMIT = 0x100,
#if defined(XPP_MENU_STICK_EVENTS) && XPP_MENU_STICK_PUSH >= 64
       ROUTE_KEYS = XPP_MENU_STICK_PUSH + 1
#else
       ROUTE_KEYS = 64
#endif
};
static struct key_route key_routes[ROUTE_KEYS];
#ifdef XPP_MENU_FN_KEYS
/* Some saved stock functions take a shortcut before the native Fn dispatcher.
 * Direct mod actions own the button's input after the binding filters have
 * declined it. Retain that ownership through the release. */
static unsigned int fn_keys_held;
static unsigned int direct_fn_slot(unsigned int key)
{
    static const unsigned short keys[] = XPP_MENU_FN_KEYS;
    unsigned int slot;
    _Static_assert(sizeof keys / sizeof keys[0] == FUNC_PROPERTIES, "Fn event order");
    if (!key) return FUNC_PROPERTIES;  /* A zero in the table is an unwired slot. */
    for (slot = 0; slot < FUNC_PROPERTIES && keys[slot] != key; ++slot) {}
    return slot;
}

static const struct xpp_menu_item *direct_fn_item(unsigned int slot)
{
    const struct xpp_menu_item *owned;
    int e;
    if (slot == FUNC_PROPERTIES || !x70_menu_rec_without_active_menu()) return 0;
    prepare();
    if (!ready || refused) return 0;
    e = func_owner(FUNC_PROPERTY + slot);
    if (e < 0 || !is_item((unsigned int)e)) return 0;
    owned = item((unsigned int)e);
    return fn_action_item(owned) && item_visible(owned) ? owned : 0;
}

static int direct_fn_key(unsigned int key, unsigned int phase)
{
    unsigned int slot = direct_fn_slot(key), bit;
    const struct xpp_menu_item *owned;
    if (slot == FUNC_PROPERTIES) return 0;
    bit = 1u << slot;
    if (phase) {
        unsigned int held = fn_keys_held & bit;
        if (phase == 0x800) fn_keys_held &= ~bit;
        return held && (phase == 0x400 || phase == 0x800);
    }
    fn_keys_held &= ~bit;
    owned = direct_fn_item(slot);
    if (!owned) return 0;
    fn_keys_held |= bit;
    owned->fn_action(owned);
    return 1;
}
#endif

const struct xpp_menu_item *xpp_menu_direct_fn_item(unsigned int key)
{
#ifdef XPP_MENU_FN_KEYS
    return direct_fn_item(direct_fn_slot(key));
#else
    (void)key;
    return 0;
#endif
}

/* Debug/tests: repeats or releases routed by their own press's answer. */
volatile unsigned int xpp_menu_routed_keys;
int xpp_menu_entries_key(unsigned int *code, unsigned int flags)
{
    unsigned int key = *code, phase = flags & 0xc00u, out;
    struct key_route route = { 1, ROUTE_SAME, ROUTE_SAME };
    int taken;
    if (refused) return 0;
#ifdef XPP_MENU_FN_KEYS
    if (direct_fn_key(key, phase)) return 1;
#endif
    /* Keys only. The `ui` loop also routes system events through here (reccont's 0x801e, 0x8041, 0xa02e ...), most
     * with flags 0: taken for a press, one arriving between a key's press and its release reset the held state, so
     * the release went to stock as itself (OK) although its press went as LEFT (KEEP: OK -> LEFT, then 0x801e).
     * Stock then kept LEFT down (held-key bitmap 0x11a82d8, set and cleared by 0x149fba0), and its REC menu ignores
     * DISP/BACK while UP/DOWN/LEFT/RIGHT is down (0x14a21d4(0)): BACK no longer closed the menu until a half-press
     * (emulator, 2026-11-11). Code 0 is stock's null event: ui_next_event 0x145754c zeroes code, argument and flags
     * of a dial event it throttles (0x200e/0x200f) and still returns it.
     * A press's answer is kept for that key alone (key_routes) until its own release, so another event, or another
     * key pressed meanwhile (two at once, or one lib/menu injects: post.c), never changes what its release becomes. */
    if (!key || key >= KEY_CODE_LIMIT) return 0;
#ifdef XPP_MENU_DYNAMIC
    if (phase == 0) dyn_restore();
#endif
    if (key >= ROUTE_KEYS) return 0;
    if (phase != 0) {
        if (!key_routes[key].live || (phase != 0x400 && phase != 0x800)) {
#if defined(XPP_MENU_IQ_PAGES) || defined(XPP_MENU_DYNAMIC)
            if (phase == 0x400) edge_wrap(key);     /* a held UP/DOWN repeats the step */
#endif
            return 0;
        }
        out = phase == 0x800 ? key_routes[key].release : key_routes[key].repeat;
        if (phase == 0x800) key_routes[key].live = 0;
        ++xpp_menu_routed_keys;
        if (out == ROUTE_CONSUME) return 1;
        if (out != ROUTE_SAME) *code = out;
        return 0;
    }
    key_routes[key].live = 0;
    taken = key_press(code, phase, &route);
    if (route.repeat != ROUTE_SAME || route.release != ROUTE_SAME) key_routes[key] = route;
#if defined(XPP_MENU_IQ_PAGES) || defined(XPP_MENU_DYNAMIC)
    if (!taken) edge_wrap(*code);
#endif
    return taken;
}

#ifdef XPP_MENU_REC_MENU_OPEN
/* post.c's EXIT continuation: the REC menu's open table while the menu is up in ui mode REC, else 0. */
unsigned int xpp_menu_exit_table(void)
{
    return ready && ui_mode == MODE_REC && menu_open ? *(volatile unsigned int *)menu_node : 0;
}
/* post.c's ui_next_event hook, for every event: with the menu closed, nothing the engine pushed is open any more (a
 * swapped row child goes back now, not at the next key press in some later menu). */
void xpp_menu_entries_event(void)
{
    if (caption_swapped && (!menu_open || *(volatile unsigned int *)menu_node != caption_parent))
        restore_caption_child();
#if defined(XPP_MENU_IQ_PAGES) || defined(XPP_MENU_DYNAMIC)
    edge_restore();
#endif
#ifdef XPP_MENU_DYNAMIC
    if (!menu_open && dyn_swapped) dyn_restore();
#endif
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_SETTINGS_NAMED_DOCUMENTS)
    xpp_menu_my_menu_refresh();
#endif
}
#endif

/* menu_table_by_key(key) -> table */
/* Debug/tests: menu opens whose I.Q. lookup found an engine page left in the node by the last session. */
volatile unsigned int xpp_menu_stale_opens;
int menu_table_by_key_hook(unsigned int *args)
{
    unsigned int e;
    int page, opening = 0;
#ifdef XPP_MENU_OPEN_LOOKUP_RETURN
    opening = args[-1] == XPP_MENU_OPEN_LOOKUP_RETURN;
#endif
    resources();
    if (refused) return 0;
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_SETTINGS_NAMED_DOCUMENTS)
    {
        struct menu_table *table = xpp_menu_my_menu_table_for_key(args[0], opening);
        if (table) {
            args[0] = (unsigned int)table;
            return 1;
        }
    }
#endif
#ifdef XPP_MENU_OPEN_LOOKUP_RETURN
    /* Stock's menu open (0x1366298 case 1) sets menu_open before it looks the tab's table up and stores it in the
     * node, so during that lookup the node still holds the table the last session closed on (an engine page when
     * the menu closed from one, by S1 or a shot). That table is not open: the lookup is told apart by its return
     * address, and answers stock's list, as stock reopens a sub-list's tab on its list. */
#endif
    (void)opening;   /* used only when the selected target enables I.Q. pages */
#ifdef XPP_MENU_IQ_PAGES
    /* The native node retains its last table after closing. Only route a REC
     * page's list key to the generated table while the REC menu is open. */
    if ((page = open_page()) >= 0 && args[0] == (page_menu((unsigned int)page) & 0xff) &&
        (menu_open || (page_menu((unsigned int)page) == PAGE_MENU &&
                       !rec_tab_list(page_list[page])))) {
        if (!opening) {
            args[0] = (unsigned int)&xpp_menu_pages[page];
            return 1;
        }
        ++xpp_menu_stale_opens;
    }

    if (args[0] >= PAGE_PLACEHOLDER_ID && args[0] < PAGE_PLACEHOLDER_ID + page_count &&
        xpp_menu_page_placeholder_tables[args[0] - PAGE_PLACEHOLDER_ID].id == args[0]) {
        args[0] = (unsigned int)&xpp_menu_page_placeholder_tables[args[0] - PAGE_PLACEHOLDER_ID];
        return 1;
    }
#elif defined(XPP_REC_PAGE_INDEX)
    if ((page = searched_page()) >= 0 && args[0] == (rec_page_index((unsigned int)page) & 0xff)) {
        args[0] = (unsigned int)&xpp_menu_pages[page];
        return 1;
    }
#else
    if (args[0] == PAGE_KEY && (page = searched_page()) >= 0) {
        args[0] = (unsigned int)&xpp_menu_pages[page];
        return 1;
    }
#endif
#ifdef XPP_MENU_DYNAMIC
    {   /* the open dynamic page answers the I.Q. key while the REC menu is up; every dynamic table its ID */
        int d = dyn_of_table(*(volatile unsigned int *)menu_node), slot = dyn_open_item();
        if (d < 0 && slot >= 0) d = dyn_of_table(xpp_menu_dynamic_values[slot].parent);  /* an item row's popup: its page */
        if (d >= 0 && opening && args[0] == (XPP_MENU_IQ & 0xff)) ++xpp_menu_stale_opens;
        else if (d >= 0 && menu_open && args[0] == (XPP_MENU_IQ & 0xff)) {
            args[0] = (unsigned int)&xpp_menu_dynamic_tables[d];
            return 1;
        }
        if (dyn_pages && args[0] >= DYN_ID && args[0] < DYN_ID + dyn_pages) {
            args[0] = (unsigned int)&xpp_menu_dynamic_tables[args[0] - DYN_ID];
            return 1;
        }
        if (dyn_pages && args[0] >= DYN_VALUE_ID && args[0] < DYN_VALUE_ID + DYN_ROWS &&
            xpp_menu_dynamic_values[args[0] - DYN_VALUE_ID].id == args[0]) {
            args[0] = (unsigned int)&xpp_menu_dynamic_values[args[0] - DYN_VALUE_ID];
            return 1;
        }
    }
#endif
    /* Entry Q and SET UP IDs interleave. Check the addressed table's live ID. */
    e = (args[0] - ENTRY_QUICK_ID) / 2;
    if (e < entries) {
        const struct menu_table *table = (args[0] - ENTRY_QUICK_ID) & 1
            ? &xpp_menu_setup_options[e] : &xpp_menu_quick[e];
        if (args[0] == table->id) {
            args[0] = (unsigned int)table;
            return 1;
        }
        if (custom_save_after_key_of(e) && args[0] == xpp_menu_custom_save_options[e].id) {
            args[0] = (unsigned int)&xpp_menu_custom_save_options[e];
            return 1;
        }
    }
#ifdef XPP_MENU_LAYOUT
    if (args[0] > PLACEHOLDER_ID && args[0] <= PLACEHOLDER_ID + ENGINE_LISTS &&
        xpp_menu_placeholder_tables[args[0] - PLACEHOLDER_ID - 1].id == args[0]) {
        args[0] = (unsigned int)&xpp_menu_placeholder_tables[args[0] - PLACEHOLDER_ID - 1];
        return 1;
    }
#endif
    e = args[0] - PAGE_ID;
    if (e < page_count && page_rows_of[e] && args[0] == xpp_menu_pages[e].id) {
        args[0] = (unsigned int)&xpp_menu_pages[e];
        return 1;
    }
    if (!chooser || args[0] != PIXEL_CHOOSER_KEY) return 0;
    args[0] = (unsigned int)&xpp_menu_choosers[chooser - 1];
    return 1;
}

/* Whether the values of a list's property are its rows' items, by which an entry's row is known: UI_MENUCOM, and
 * CONNECTION SETTING's own property. */
static int item_property(unsigned int property)
{
#ifdef XPP_STOCK_SECTION_CONNECTION_PROPERTY
    if (property == XPP_STOCK_SECTION_CONNECTION_PROPERTY) return 1;
#endif
    return property == MENUCOM_PROPERTY;
}

/* An entry's property, a FUNCx/QMENU property with an entry's row key, or the
 * UI_MENUCOM item of an entry with a list or page row, or of a page's row. */
static int entry_request(unsigned int property, unsigned int key)
{
    if (property == MENUCOM_PROPERTY) {
        unsigned int e = key - ENTRY_ITEM;
        unsigned int p = key - PAGE_ITEM;
        if (e < entries && (setup_of(e) || page_of(e) >= 0 || custom_save_after_key_of(e))) return 1;
        if (p < page_count) return 1;
    }
#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
    if (ui_mode == MODE_PLAY && property == XPP_STOCK_SECTION_RAW_CONVERSION_PROPERTY) {
        unsigned int e = key - ENTRY_ITEM;
        if (e < entries && setup_of(e) == XPP_MENU_SETUP_RAW_CONVERSION) return 1;
    }
#endif
#ifdef XPP_STOCK_SECTION_CONNECTION_PROPERTY
    if (property == XPP_STOCK_SECTION_CONNECTION_PROPERTY) {
        unsigned int e = key - ENTRY_ITEM;
        if (e < entries && setup_of(e) == XPP_MENU_SETUP_CONNECTION) return 1;
    }
#endif
    return entry_by_property(property) >= 0 ||
        ((func_property(property) || quick_property(property)) && entry_by_key(key) >= 0);
}

#if defined(XPP_MENU_ROW_GREY) || defined(XPP_MENU_ROW_HIDE)
/* Target-header switches (off by default, so other bodies' builds are unchanged): the mods'
 * XPP_MENU_ROW_RULE declarations (xpp_menu_entries.h), collected by the link. */
extern const struct xpp_menu_row_rule __xpp_menu_rows_start[], __xpp_menu_rows_end[];
#endif
#ifdef XPP_MENU_ROW_GREY
/* A rule's gray(property, value), asked with menucom_request's arguments before anything else;
 * nonzero answers 2 (shown disabled) without stock's query. */
static int row_grey(unsigned int property, unsigned int value)
{
    const struct xpp_menu_row_rule *rule;
    if (refused) return 0;
    for (rule = __xpp_menu_rows_start; rule < __xpp_menu_rows_end; ++rule)
        if (rule->grey && rule->grey(property, value)) return 1;
    return 0;
}
#endif

#ifdef XPP_MENU_LAYOUT
/* A placeholder row's item (property 6) or its child's property. */
static int placeholder_request(unsigned int property, unsigned int value)
{
    return property == PLACEHOLDER_PROPERTY || (property == MENUCOM_PROPERTY && placeholder_key(value));
}
#endif
#ifdef XPP_MENU_DYNAMIC
/* A dynamic row (property 6 with its key) or its value table's property: -1 not one, else 0 enabled, 2 gray. */
static int dyn_request(unsigned int property, unsigned int value)
{
    unsigned int row = 0;
    int slot = property == MENUCOM_PROPERTY ? dyn_slot_of_key(value) : dyn_slot_of_property(property), d;
    if (slot < 0) return -1;
    d = dyn_page_of_slot(slot, &row);
    return d >= 0 && dyn(d)->grey && dyn(d)->grey(row) ? 2 : 0;
}
#endif

#ifdef XPP_STOCK_SECTION_CONNECTION_PROPERTY
/* CONNECTION SETTING has its own property. Our commands need no SETPARAM
 * record; stock rows (including Instax) keep stock's dependency policy. */
static int connection_command(unsigned int property, unsigned int key)
{
    unsigned int e = key - ENTRY_ITEM;
    return property == XPP_STOCK_SECTION_CONNECTION_PROPERTY && e < entries &&
           is_item(e) && setup_of(e) == XPP_MENU_SETUP_CONNECTION && action_row(item(e));
}
#endif

/* menucom_request(property, value) -> enum in xpp_menu_hidden.h */
int menucom_request_hook(unsigned int *args)
{
    if (!menu_mode()) return 0;
    note_open();
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_SETTINGS_NAMED_DOCUMENTS)
    {
        unsigned int answer;
        if (xpp_menu_my_menu_request(args[0], args[1], &answer)) {
            args[0] = answer;
            return 1;
        }
    }
#endif
#ifdef XPP_MENU_LAYOUT
    if (placeholder_request(args[0], args[1])) {    /* a placeholder row: shown disabled */
        args[0] = 2;
        return 1;
    }
#endif
#ifdef XPP_MENU_DYNAMIC
    {
        int answer = dyn_request(args[0], args[1]);
        if (answer >= 0) { args[0] = (unsigned int)answer; return 1; }
    }
#endif
#ifdef XPP_MENU_ROW_GREY
    if (row_grey(args[0], args[1])) {
        args[0] = 2;
        return 1;
    }
    if (!refused) {
        const struct xpp_menu_row_rule *rule;
        for (rule = __xpp_menu_rows_start; rule < __xpp_menu_rows_end; ++rule) {
            if (rule->enable && rule->enable(args[0], args[1])) {
                args[0] = 0;
                return 1;
            }
        }
    }
#endif
    if (xpp_menu_stock_like) xpp_menu_stock_like(args[0], &args[1]);
    if (!entry_request(args[0], args[1])) return 0;
    {
        int owner = item_property(args[0]) ? (int)(args[1] - ENTRY_ITEM) :
            (func_property(args[0]) || quick_property(args[0])) ? entry_by_key(args[1]) :
            entry_by_property(args[0]);
        if (owner >= 0 && entry_hidden((unsigned int)owner)) {
            args[0] = XPP_MENU_ROW_HIDDEN;
            return 1;
        }
    }
    if (item_property(args[0])) {
        unsigned int e = args[1] - ENTRY_ITEM;
        if (e >= xpp_entries && e < entries) {
            const struct xpp_menu_item *owned = item(e);
            int visible = item_visible(owned);
            args[0] = xpp_menu_item_row_state(visible, owned->heading != 0,
                                              visible && owned->dynamic_choices && !count_of(e));
            return 1;
        }
        e = args[1] - PAGE_ITEM;
        if (e < page_count && !page_filled(e)) {
            args[0] = XPP_MENU_ROW_HIDDEN;
            return 1;
        }
    }
    args[0] = 0;
    return 1;
}

/* setp_check_dependencies(level, property, row key): nonzero records SETPARAM */
int setp_check_dependencies_hook(unsigned int *args)
{
    if (!menu_mode()) return 0;
    note_open();
#ifdef XPP_STOCK_SECTION_CONNECTION_PROPERTY
    if (connection_command(args[1], args[2])) {
        args[0] = 0;
        return 1;
    }
#endif
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_SETTINGS_NAMED_DOCUMENTS)
    {
        unsigned int answer;
        if (xpp_menu_my_menu_dependency(args[1], args[2], &answer)) {
            args[0] = answer;
            return 1;
        }
    }
#endif
#ifdef XPP_MENU_LAYOUT
    if (placeholder_request(args[1], args[2])) {    /* nothing to record */
        args[0] = 0;
        return 1;
    }
#endif
#ifdef XPP_MENU_DYNAMIC
    if (dyn_request(args[1], args[2]) >= 0) {        /* a dynamic row: nothing to record; an item row as an entry's */
        int slot = args[1] == MENUCOM_PROPERTY ? dyn_slot_of_key(args[2]) : dyn_slot_of_property(args[1]);
        args[0] = dyn_item_slot(slot) >= 0 ? 1 : 0;
        return 1;
    }
#endif
    if (xpp_menu_stock_like) xpp_menu_stock_like(args[1], &args[2]);
    if (!entry_request(args[1], args[2])) return 0;
    args[0] = 1;
    return 1;
}

/* Every cursor move in a value list applies its row (the staged preview), so
 * scrolling to an entry's row has stored each stock row passed on the way.
 * Stock's bank_snapshot(0) is the menu's checkpoint: it runs when the menu
 * opens and after each MENU/OK that commits a value (not per popup), and
 * DISP/BACK's bank_snapshot(1) returns to it. At every checkpoint in a menu
 * mode the library records the row key of each field it may hand back,
 * FUNC1..8_SET and the 16 QMENU slots, as stock's setp_effective_get computes
 * it for the list (stock setp_get and conv_lookup bodies, reads of bank 0,
 * which equals the checkpoint then), per field rather than for the button or
 * slot being edited. Choosing an
 * entry hands stock's apply the recorded key, so stock writes the field back
 * to its checkpoint value and overwrites every preview passed on the way. No
 * mod code calls bank_snapshot(1), and DISP/BACK stays stock's own restore.
 * Before a checkpoint, or after a hook ran outside the menu modes, nothing is
 * applied. */
extern volatile unsigned char ui_mode;
enum { CHECKPOINT_MODE_FIRST = 3, CHECKPOINT_MODE_LAST = 6 };   /* REC .. SETUP_PLAY */
static int checkpoint_valid;
static unsigned int checkpoint_func[FUNC_PROPERTIES], checkpoint_stock[FUNC_PROPERTIES];
static unsigned int checkpoint_quick[Q_PROPERTIES];
#ifdef FM_XT20_STOCK_MENU
static unsigned int checkpoint_quick_owners[XPP_MENU_ENTRIES];
#endif
volatile unsigned int xpp_menu_checkpoints;      /* checkpoints recorded (tests) */
typedef unsigned int setp_get_fn(unsigned int, unsigned int);
typedef unsigned int conv_lookup_fn(unsigned int, unsigned int, unsigned int, unsigned int);
void setp_get_hook_stock(void);       /* defined by FM_HOOK_ENTRY_ARGS below */
void conv_lookup_hook_stock(void);

static int checkpoint_mode(void)
{
    unsigned int mode = ui_mode;
    return mode >= CHECKPOINT_MODE_FIRST && mode <= CHECKPOINT_MODE_LAST;
}

/* The row key list (FUNC_PROPERTY or Q_PROPERTY) shows for field: stock
 * setp_effective_get's case for the list (0x150052c, 0x1500848) without its
 * alias to the edited button or slot. */
static unsigned int field_key(unsigned int list, unsigned int field)
{
    unsigned int value = FM_ENTRY_ARGS_STOCK(setp_get_hook, setp_get_fn)(field, 0);
    return FM_ENTRY_ARGS_STOCK(conv_lookup_hook, conv_lookup_fn)(list, value, 1, 0);
}

#ifdef FM_XT20_STOCK_MENU
/* The assignment grid converts a raw slot value before looking up its
 * artwork. Its direct call bypasses the assignment chooser's shown value. */
extern char quick_editor_conversion_call[];
static unsigned int FM_Menu_quickEditorKey(unsigned int property, unsigned int raw,
                                           unsigned int from, unsigned int to)
{
    unsigned int key;
    if (ready && menu_mode() && property == Q_PROPERTY && from == 1 && to == 0) {
        int e = entry_by_key(raw);
        if (e >= 0 && assignable_entry((unsigned int)e, XPP_MENU_EXCLUDE_Q)) return raw;
        key = FM_ENTRY_ARGS_STOCK(conv_lookup_hook, conv_lookup_fn)(property, raw, from, to);
        return quick_replacement && key == quick_replacement->retired_key ?
            quick_replacement->empty_key : key;
    }
    return FM_ENTRY_ARGS_STOCK(conv_lookup_hook, conv_lookup_fn)(property, raw, from, to);
}
X70MOD_RECORD(X70MOD_KIND_BL, &quick_editor_conversion_call, &FM_Menu_quickEditorKey,
              FM_STOCK_WORD(quick_editor_conversion_call), "Quick editor choice conversion");
#endif

int xpp_menu_quick_selected(const struct xpp_menu_entry *wanted)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    unsigned int slot;
    int owned;
    if (!ready || ui_mode != MODE_REC || !menu_open || node[1] != QUICK_SCREEN_ID) return 0;
    slot = node[2];
    if (slot >= Q_PROPERTIES) return 0;
    owned = quick_owner(slot);
    if (owned >= 0) return !is_item((unsigned int)owned) && entry((unsigned int)owned) == wanted;
    return quick_replacement && quick_replacement->entry == wanted &&
        field_key(Q_PROPERTY, Q_PROPERTY + slot) == quick_replacement->choice_key;
}

/* 24 stock setp_get and 24 conv_lookup body calls: reads only, in the menu modes only. */
static void record_checkpoint(void)
{
    unsigned int i;
    for (i = 0; i < FUNC_PROPERTIES; ++i) {
        unsigned int property = FUNC_PROPERTY + i;
        int assigned = func_owner(property);
        /* The native FUNC bytes deliberately stay stock when a mod row is
         * selected. Snapshot its RAM owner as the committed list value so a
         * later DISP/BACK bank restore does not undo that assignment, and the
         * field's stock key for the apply that leaves those bytes alone. */
        checkpoint_stock[i] = field_key(FUNC_PROPERTY, property);
        checkpoint_func[i] = assigned >= 0 ? entry_key((unsigned int)assigned) : checkpoint_stock[i];
    }
    for (i = 0; i < Q_PROPERTIES; ++i) checkpoint_quick[i] = field_key(Q_PROPERTY, Q_PROPERTY + i);
#ifdef FM_XT20_STOCK_MENU
    for (i = 0; i < entries; ++i) checkpoint_quick_owners[i] = xpp_menu_q_owned[i];
#endif
    xpp_menu_fn_assignment_checkpoint();
    checkpoint_valid = 1;
    ++xpp_menu_checkpoints;
}

void xpp_menu_fn_assignment_loaded(void)
{
    unsigned int slot;
    if (!checkpoint_valid || !checkpoint_mode()) return;
    for (slot = 0; slot < FUNC_PROPERTIES; ++slot) {
        int assigned = func_owner(FUNC_PROPERTY + slot);
        checkpoint_stock[slot] = field_key(FUNC_PROPERTY, FUNC_PROPERTY + slot);
        checkpoint_func[slot] = assigned >= 0 ? entry_key((unsigned int)assigned)
            : checkpoint_stock[slot];
    }
}

/* Point args at stock's apply of property's checkpoint key; 0 when there is none. */
static int restore_checkpoint(unsigned int *args, unsigned int property)
{
    int found = checkpoint_valid && (func_property(property) || quick_property(property));
    ++xpp_menu_preview_restores[!found];
    if (!found) return 0;
    args[1] = func_property(property) ? checkpoint_stock[property - FUNC_PROPERTY]
                                      : checkpoint_quick[property - Q_PROPERTY];
    return 1;
}

/* Keep optional dynamic-catalog state in step with the saved choice index. */
static void save_value(unsigned int e)
{
    saved_value[e] = get_of(e);
    if (is_item(e) && item(e)->dynamic_choices && item(e)->dynamic_choices->checkpoint)
        item(e)->dynamic_choices->checkpoint(item(e));
    if (!is_item(e) && entry(e)->checkpoint) entry(e)->checkpoint();
}

/* MENU/OK accepted entry e's value: tell a catalog that asked (each cursor move has applied already). */
static void commit_value(unsigned int e)
{
    const struct xpp_menu_item *owned = is_item(e) ? item(e) : 0;
    ++xpp_menu_commits;
    if (owned && owned->dynamic_choices && owned->dynamic_choices->commit)
        owned->dynamic_choices->commit(owned, get_of(e));
}

#ifdef FM_XT20_STOCK_MENU
enum xpp_menu_focal_table xpp_menu_focal_table_kind(const struct menu_table *table)
{
    unsigned int address = (unsigned int)table;
    int e, d;
    if (!ready || refused || !table) return XPP_MENU_FOCAL_OTHER;
    if (table_index(address, xpp_menu_pages, page_count) >= 0)
        return XPP_MENU_FOCAL_PAGE;
    d = dyn_of_table(address);
    if (d >= 0)
        return dyn((unsigned int)d)->native_screen ? XPP_MENU_FOCAL_NATIVE_SCREEN :
            XPP_MENU_FOCAL_DYNAMIC_PAGE;
    e = table_index(address, xpp_menu_dynamic_values, DYN_ROWS);
    if (e >= 0)
        return dyn_item_slot(e) >= 0 ? XPP_MENU_FOCAL_CHOICES : XPP_MENU_FOCAL_CAPTION;
    e = table_index(address, xpp_menu_setup_options, entries);
    if (e >= 0)
        return count_of((unsigned int)e) ? XPP_MENU_FOCAL_CHOICES : XPP_MENU_FOCAL_CAPTION;
    if (table_index(address, FM_Menu_pageCaptions, page_count) >= 0)
        return XPP_MENU_FOCAL_CAPTION;
    return XPP_MENU_FOCAL_OTHER;
}

int xpp_menu_focal_dynamic_row_opens(const void *table, unsigned int row, int fallback)
{
    int page = dyn_of_table((unsigned int)table);
    if (page < 0 || row >= dyn_count[page] || !dyn((unsigned int)page)->opens) return fallback;
    return dyn((unsigned int)page)->opens(row);
}

int xpp_menu_focal_dynamic_row_heading(const void *table, unsigned int row)
{
    int page = dyn_of_table((unsigned int)table);
    return page >= 0 && row < dyn_count[page] && dyn((unsigned int)page)->heading &&
        dyn((unsigned int)page)->heading(row);
}

int xpp_menu_focal_dynamic_row_differs(const void *table, unsigned int row)
{
    int page = dyn_of_table((unsigned int)table);
    return page >= 0 && row < dyn_count[page] && dyn((unsigned int)page)->value_differs &&
        dyn((unsigned int)page)->value_differs(row);
}

unsigned int xpp_menu_focal_dynamic_row_icon(const void *table, unsigned int row)
{
    int page = dyn_of_table((unsigned int)table);
    if (page < 0 || row >= dyn_count[page] || !dyn((unsigned int)page)->icon) return 0;
    unsigned int icon = dyn((unsigned int)page)->icon(row);
    return icon == XPP_MENU_DYN_NO_ICON_COLUMN ? 0 : icon;
}

static const struct xpp_menu_item *focal_choice_item(const struct menu_table *table)
{
    int e = table_index((unsigned int)table, xpp_menu_setup_options, entries);
    if (e >= 0) return is_item((unsigned int)e) ? item((unsigned int)e) : 0;
    e = dyn_item_slot(table_index((unsigned int)table, xpp_menu_dynamic_values, DYN_ROWS));
    return e < 0 ? 0 : dyn_live[e];
}

int xpp_menu_focal_prepare_choices(const struct menu_table *table)
{
    int e;
    const struct xpp_menu_item *owned;
    if (xpp_menu_focal_table_kind(table) != XPP_MENU_FOCAL_CHOICES) return 0;
    owned = focal_choice_item(table);
    if (owned && (row_activates(owned) ||
        (owned->dynamic_choices && owned->dynamic_choices->keep_open))) return 0;
    e = table_index((unsigned int)table, xpp_menu_setup_options, entries);
    return e < 0 || (!entry_hidden((unsigned int)e) && !show_values((unsigned int)e) &&
                     count_of((unsigned int)e));
}

int xpp_menu_focal_choice_allowed(const struct menu_table *table, unsigned int key)
{
    const struct xpp_menu_item *owned = focal_choice_item(table);
    const struct xpp_menu_choices *catalog = owned ? owned->dynamic_choices : 0;
    return !catalog || !catalog->allowed || catalog->allowed(owned, key);
}

/* menu-tree is optional on a native card. Projected items can carry the
 * confirmation policy of their action without changing the native row ABI. */
extern int FM_Projection_choiceRequiresConfirmation(const struct xpp_menu_item *item)
    __attribute__((weak));
int xpp_menu_focal_choice_requires_confirmation(const struct menu_table *table)
{
    const struct xpp_menu_item *owned = focal_choice_item(table);
    return owned && FM_Projection_choiceRequiresConfirmation &&
        FM_Projection_choiceRequiresConfirmation(owned);
}

const char *xpp_menu_focal_choice_text(const struct menu_table *table, unsigned int key)
{
    int e = table_index((unsigned int)table, xpp_menu_setup_options, entries);
    if (e < 0 || key >= count_of((unsigned int)e)) return 0;
    if (is_item((unsigned int)e)) {
        const struct xpp_menu_item *owned = item((unsigned int)e);
        if (owned->dynamic_choices) return owned->dynamic_choices->label(owned, key);
        return owned->choice_labels[key];
    }
    return labels[value_label((unsigned int)e, key)];
}

void xpp_menu_focal_commit_choice(const struct menu_table *table, unsigned int key)
{
    int e = table_index((unsigned int)table, xpp_menu_setup_options, entries);
    if (e >= 0) {
        if (key < count_of((unsigned int)e)) commit_value((unsigned int)e);
    } else {
        const struct xpp_menu_item *owned = focal_choice_item(table);
        if (owned && owned->dynamic_choices && owned->dynamic_choices->commit)
            owned->dynamic_choices->commit(owned, key);
    }
}
#endif

static void restore_value(unsigned int e)
{
    const struct xpp_menu_item *owned = is_item(e) ? item(e) : 0;
    if (owned && owned->dynamic_choices && owned->dynamic_choices->restore)
        owned->dynamic_choices->restore(owned);
    else if (!owned && entry(e)->restore)
        entry(e)->restore();
    else
        set_of(e, saved_value[e]);
}
/* A card's owner of the assignments' persistence (lib/menu/xpp-assignments with XPP_MENU_ASSIGN_PERSIST):
 * called on the ui task after an Fn or Q assignment of an entry changed. Weak: none by default. */
extern void xpp_menu_assignments_changed(void) __attribute__((weak));

/* Assign key's entry (none for a stock key) to bit in the owned masks. */
static int assign(volatile unsigned int *owned, unsigned int bit, unsigned int property, unsigned int key)
{
    int e, chosen = entry_by_key(key), was = owner(owned, (unsigned int)__builtin_ctz(bit));
    xpp_menu_assign_last = property << 16 | key;
    for (e = 0; e < XPP_MENU_ENTRIES; ++e) owned[e] &= ~bit;
    if (chosen < 0) {                       /* a stock row: the mod row (if any) is cleared */
        if (was >= 0 && xpp_menu_assignments_changed) xpp_menu_assignments_changed();
        return 0;
    }
    owned[chosen] |= bit;
    show_values((unsigned int)chosen);   /* the Q tile and the Fn chooser draw its rows */
    if (chosen != was && xpp_menu_assignments_changed) xpp_menu_assignments_changed();
    return 1;
}

/* ---- Fn/Q assignments for a persistence owner (ui task only) ---- */
/* The entry the Fn button property slot (FUNC1_SET + slot, below XPP_FN_PROPERTIES) or Q slot (0 .. 15) is assigned to, or -1. */
int xpp_menu_assigned(int quick, unsigned int slot)
{
    if (slot >= (quick ? (unsigned int)Q_PROPERTIES : (unsigned int)FUNC_PROPERTIES)) return -1;
    return quick ? quick_owner(slot) : owner(xpp_menu_fn_owned, slot);
}
int xpp_menu_assignment_home(unsigned int key, struct xpp_menu_assignment_home *out)
{
    int e, page;
    prepare();
    e = ready ? entry_by_key(key) : -1;
    if (e < 0) return 0;
    page = page_of((unsigned int)e);
#ifdef XPP_MENU_IQ_PAGES
    out->list = page >= 0 ? page_list[page] : setup_of((unsigned int)e);
#else
    out->list = page < 0 ? setup_of((unsigned int)e)
        : pages[page]->parent ? pages[page]->parent->list : 0;
#endif
    out->page = page >= 0 ? labels[page_label((unsigned int)page)] : 0;
    out->after_key = is_item((unsigned int)e) ? item((unsigned int)e)->fn_after_key : 0;
    if (!out->list && is_item((unsigned int)e)) out->list = item((unsigned int)e)->assignment_list;
    return 1;
}
/* An entry's title (an item's label), or 0. Builds the entries on first use. */
const char *xpp_menu_entry_title(unsigned int e)
{
    prepare();
    if (!ready || e >= entries) return 0;
    return is_item(e) ? item(e)->label : entry(e)->title;
}
static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
/* The assignable entry (one with a value, so it has Fn and Q rows) titled title, or -1. */
int xpp_menu_entry_by_title(const char *title)
{
    unsigned int e;
    int first = -1;
    const char *t;
    prepare();
    /* Two rows can share a title (RAW CONVERSION's own COLOR CHROME EFFECT):
     * the one the Fn and Q lists offer is the one an assignment names. */
    for (e = 0; ready && e < entries; ++e) {
        if (!entry_published(e) || !(t = xpp_menu_entry_title(e)) ||
            !(count_of(e) || FN_ONLY(e)) || !same_text(t, title)) continue;
        if (assignable_entry(e, XPP_MENU_EXCLUDE_Q) || fn_assignable_entry(e)) return (int)e;
        if (first < 0) first = (int)e;
    }
    return first;
}
unsigned int xpp_menu_title_icon(unsigned int word)
{
    unsigned int e;
    for (e = 0; word && ready && e < entries; ++e)
        if (is_item(e) && item(e)->assignment_title_resource == word) return item(e)->icon_resource;
    return 0;
}
/* Assign entry e (-1: none) to the slot, as choosing it in the Fn or Q list does (the stored stock FUNCx/QMENU
 * value is not touched). No change notification: the owner is restoring. 0 done, -22 bad slot or entry. */
int xpp_menu_assign_slot(int quick, unsigned int slot, int e)
{
    volatile unsigned int *owned = quick ? xpp_menu_q_owned : xpp_menu_fn_owned;
    unsigned int i;
    prepare();
    if (!ready || slot >= (quick ? (unsigned int)Q_PROPERTIES : (unsigned int)FUNC_PROPERTIES) ||
        e >= (int)entries || (e >= 0 && !entry_published((unsigned int)e)) ||
        (e >= 0 && !count_of((unsigned int)e) && !FN_ONLY((unsigned int)e)) ||
        (quick && e >= 0 && !assignable_entry((unsigned int)e, XPP_MENU_EXCLUDE_Q)) ||
        (!quick && e >= 0 && !fn_assignable_entry((unsigned int)e))) return -22;
    for (i = 0; i < XPP_MENU_ENTRIES; ++i) owned[i] &= ~(1u << slot);
    if (e >= 0) {
        owned[e] |= 1u << slot;
        show_values((unsigned int)e);       /* the restored entry's value/Q tables */
    }
    return 0;
}

static void restore_fn_checkpoint(void)
{
    unsigned int slot;
    for (slot = 0; slot < FUNC_PROPERTIES; ++slot) {
        unsigned int property = FUNC_PROPERTY + slot;
        assign(xpp_menu_fn_owned, 1u << slot, property, checkpoint_func[slot]);
        xpp_menu_fn_assignment_restore_checkpoint(slot);
    }
}

/* An entry key chosen in a FUNCx/QMENU list (property the field it assigns):
 * stock applies the checkpoint key (the field keeps its stored value), or,
 * before a checkpoint, nothing is applied. */
static int assigned(unsigned int *args, unsigned int property)
{
    if (restore_checkpoint(args, property)) return 0;
    args[0] = 0;
    return 1;
}

/* setp_apply_row(property, row key): conv_lookup (0xb524e8) maps the key to stored values */
int setp_apply_row_hook(unsigned int *args)
{
    int e;
    if (xpp_menu_apply_seen) xpp_menu_apply_seen(args[0], args[1]);
    if (recipes_xpp_apply_seen) recipes_xpp_apply_seen(args[0], args[1]);
    if (xpp_menu_apply_note) xpp_menu_apply_note(args[0], args[1]);
    if (!menu_mode()) return 0;
    note_open();
    if (!checkpoint_mode()) checkpoint_valid = 0;
#if defined(FM_XT20_STOCK_MENU) && !defined(FM_SETTINGS_NAMED_DOCUMENTS)
    if (xpp_menu_my_menu_apply(args[0], args[1])) return 1;
#endif
#ifdef XPP_MENU_LAYOUT
    if (args[0] == PLACEHOLDER_PROPERTY) {         /* no setting behind a placeholder: store nothing */
        args[0] = 0;
        return 1;
    }
#endif
#ifdef XPP_MENU_DYNAMIC
    if (dyn_slot_of_property(args[0]) >= 0) {       /* no setting behind a dynamic row: store nothing */
        int slot = dyn_item_slot(dyn_slot_of_property(args[0]));   /* an item row: its choice, as an entry's */
        if (slot >= 0 && args[1] < dyn_choice_count[slot]) dyn_item_set(slot, args[1]);
        args[0] = 0;
        return 1;
    }
#endif
#ifdef XPP_MENU_DRAW_LABEL
    if (xpp_menu_stock_refuse && xpp_menu_stock_refuse(args[0])) {   /* a row the film bakes in: store nothing */
        args[0] = 0;
        return 1;
    }
#endif
#if defined(FM_XT20_STOCK_MENU) && defined(XPP_MENU_PREVIEW_APPLY_ROW_RETURN)
    /* Opening Fn Film Simulation and moving its cursor stage stock rows.
     * The LUT selection changes only when the user confirms a stock film. */
    if (xpp_menu_stock_preview && args[-1] == XPP_MENU_PREVIEW_APPLY_ROW_RETURN &&
        args[0] == XPP_SETP_FILM_SIM && xt20_fn_film_table()) {
        if (xpp_menu_stock_preview(args)) return 1;
    } else
#endif
    if (xpp_menu_stock_apply && xpp_menu_stock_apply(args)) return 1;
    if (func_property(args[0])) {
        unsigned int property = assigned_property(args[0]);
        unsigned int slot;
        int chosen, mod_row;
        if (!func_property(property)) return 0;
        slot = property - FUNC_PROPERTY;
        chosen = entry_by_key(args[1]);
        mod_row = assign(xpp_menu_fn_owned, 1u << slot, property, args[1]);
        xpp_menu_fn_assignment_selected(slot,
            chosen >= 0 && is_item((unsigned int)chosen) ? item((unsigned int)chosen) : 0);
        if (!mod_row) return 0;
        return assigned(args, property);
    }
    if (args[0] == Q_PROPERTY) {
        if (quick_slot() >= Q_PROPERTIES) return 0;
        if (!assign(xpp_menu_q_owned, 1u << quick_slot(), Q_PROPERTY + quick_slot(), args[1])) return 0;
        return assigned(args, Q_PROPERTY + quick_slot());
    }
    e = entry_by_property(args[0]);
    if (e < 0) return 0;
    if (args[1] < count_of((unsigned int)e)) set_of((unsigned int)e, args[1]);
    args[0] = 0;
    return 1;
}

/* Stock asks for the value row e shows: the row of a value list another row holds gets e's row count and e's
 * rendering of value v in its slot, which stock reads next (menu_value_resource). The other slots keep what they
 * held; e's popup, chooser or Q table renders them all before it opens (note_open). */
static void hold_value(unsigned int e, unsigned int v)
{
    const unsigned int c = catalog_of[e];
    unsigned int n, count = count_of(e);
    if (values_holder[c] == e + 1 || !values_shown[c] || v >= count) return;
    for (n = 0; n < count; ++n) value_rows_of(e)[n].key = n;
    value_rows_of(e)[count] = (struct menu_row){ROW_END, 0};
    render_value(e, v);
    values_holder[c] = 0;
}

/* The row key a property shows: a FUNCx/QMENU property assigned to an entry
 * shows the entry's key, an entry's property its value. */
static int shown(unsigned int property, unsigned int *key, unsigned int caller, int quick)
{
    int e, open;
    unsigned int c;
    int quick_value = -1;
#ifdef XPP_MENU_LAYOUT
    if (property == PLACEHOLDER_PROPERTY) { *key = 0; return 1; }   /* no setting: row key 0 */
#endif
#ifdef XPP_MENU_DYNAMIC
    if (dyn_slot_of_property(property) >= 0) {     /* a dynamic row's value: row key 0; an item row's: its choice */
        int slot = dyn_item_slot(dyn_slot_of_property(property));
        *key = slot >= 0 ? dyn_item_get(slot) : 0;
        return 1;
    }
#endif
    if (xpp_menu_owner_shown && xpp_menu_owner_shown(property, key)) return 1;
    if (xpp_menu_stock_shown && xpp_menu_stock_shown(property, key, caller)) return 1;
    if (func_property(property) || quick_property(property)) resources();
    e = property_owner(property);
    if (e >= 0) { *key = entry_key((unsigned int)e); return 1; }
    if (quick_replacement && property == Q_PROPERTY &&
        *(volatile unsigned int *)menu_node == (unsigned int)quick_menu_item_table &&
        quick_slot() < Q_PROPERTIES &&
        field_key(Q_PROPERTY, Q_PROPERTY + quick_slot()) == quick_replacement->retired_key) {
        *key = quick_replacement->empty_key;
        return 1;
    }
    if (property >= PAGE_ID && property < PAGE_ID + page_count) {
        unsigned int p = property - PAGE_ID, slot;
        if (!page_caption_slots[p]) return 0;
        slot = page_caption_slots[p] - 1;
        setup_option_resources[slot].words[1] = setup_option_resources[slot].words[2] =
            page_value_resource(pages[p]);
        *key = 0;
        return 1;
    }
    e = entry_by_property(property);
    if (e < 0) return 0;
    c = catalog_of[e];
    if (!count_of((unsigned int)e) && is_item((unsigned int)e) && item(e)->value_resource_fn) {
        unsigned int slot = value_slot((unsigned int)e, 0);
        setup_option_resources[slot].words[1] = setup_option_resources[slot].words[2] =
            page_value_resource(item(e));
        release_values((unsigned int)e);
        *key = 0;
        return 1;
    }
    if (quick && is_item((unsigned int)e)) {
        const struct xpp_menu_item *owned = item((unsigned int)e);
        if (owned->dynamic_choices && owned->dynamic_choices->quick_current)
            quick_value = owned->dynamic_choices->quick_current(owned);
    }
    *key = quick_value >= 0 && (unsigned int)quick_value < count_of((unsigned int)e)
        ? (unsigned int)quick_value : get_of((unsigned int)e);
    /* List captions and popup choices share stock table storage. Undo the
     * previous list override before either publishing another or drawing the
     * popup, even when stock queried it before changing the open node. */
    if (caption_active[c]) {
        setup_option_resources[value_slot(c, caption_row[c])].words[FM_MENU_OPTION_CAPTION_WORD] = caption_resource[c];
        caption_active[c] = 0;
    }
    open = open_entry();
    if (open >= 0 && catalog_of[open] == c) return 1;  /* a popup of the list is open: the slots are its */
    hold_value((unsigned int)e, *key);
    if (is_item((unsigned int)e) && *key < count_of((unsigned int)e) && item(e)->value_resource_fn) {
        unsigned int resource = item(e)->value_resource_fn(item(e));
        unsigned int caption = item(e)->choice_resource_fn ? item(e)->choice_resource_fn(item(e), *key) : 0;
        if (!caption) {
            caption_row[c] = *key;
            caption_resource[c] = setup_option_resources[value_slot(c, *key)].words[FM_MENU_OPTION_CAPTION_WORD];
            caption_active[c] = 1;
            setup_option_resources[value_slot(c, *key)].words[FM_MENU_OPTION_CAPTION_WORD] =
                resource ? resource : TAG | value_label(e, *key);
        }
    }
    return 1;
}

#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
/* The PLAY converter applies through its own setter instead of setp_apply_row.
 * Its native picker calls this on confirmation, with the same property/key ABI. */
int FM_Menu_applyRawChoice(unsigned int *args)
{
    int e = entry_by_property(args[0]);
    if (ui_mode != MODE_PLAY || e < 0 || setup_of((unsigned int)e) != XPP_MENU_SETUP_RAW_CONVERSION)
        return 0;
    if (args[1] < count_of((unsigned int)e))
        set_of((unsigned int)e, args[1]);
    return 1;
}
FM_HOOK_ENTRY_ARGS(raw_film_apply, FM_Menu_applyRawChoice);
#endif

/* setp_effective_get(property) -> row key (popup cursor and marker) */
int setp_effective_get_hook(unsigned int *args)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    if (!menu_mode()) return 0;
    note_open();
    return shown(args[0], &args[0], args[-1], node[1] == QUICK_SCREEN_ID);
}

#if defined(XPP_REC_PAGE_INDEX) && !defined(XPP_MENU_IQ_PAGES)
/* Stock keeps the last row of a list by its number, and asks for it when a list of choices closes with MENU/OK. A page
 * and a page below it share the number, and the memory holds the row of the upper one, so the cursor went to the first
 * row (X-S10 3.11, question at 0x01ec5f30). The key of the row the node came back to, or ROW_END: stock's answer
 * stands, also for a page that opens (row 0), where it is the row the page was left on. */
static unsigned int returned_row_key(unsigned int number)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    int page = table_index(node[0], xpp_menu_pages, page_count);
    if (page < 0 || number != (rec_page_index((unsigned int)page) & 0xff)) return ROW_END;
    return node[2] && node[2] < page_rows_of[page] ? PAGE_ROW_RECORDS(page)[node[2]].key : ROW_END;
}
#endif

/* menu_shown_value(1, 1, table key, property) -> row key; the Fn list shows
 * each FUNCx before it is entered */
int menu_shown_value_hook(unsigned int *args)
{
    if (!menu_mode()) return 0;
    note_open();
#if defined(XPP_REC_PAGE_INDEX) && !defined(XPP_MENU_IQ_PAGES)
    if (args[3] == MENUCOM_PROPERTY && ready && menu_open && returned_row_key(args[2]) != ROW_END) {
        args[0] = returned_row_key(args[2]);
        return 1;
    }
#endif
#if defined(XPP_MENU_IQ_PAGES) || defined(XPP_MENU_DYNAMIC)
    /* The REC menu's cursor memory (property 6) for key 0x32: after a pop onto a list, the node code
     * (0x1366ba4) asks it for the row to put the cursor on and finds that key in the open table. An I.Q.
     * page shares key 0x32 with the I.Q. list, whose memory holds the I.Q. row the page opened from, so a
     * page row's popup closed with MENU/OK put the cursor on the page's first row. While an I.Q. page is the
     * open table the answer is the key of the row the node's cursor is on (restored from the node stack). An
     * AF/MF page (XPP_MENU_AFMF) shares the AF/MF tab's key 0x33 the same way.
     * SET UP pages sharing their root's key also need the restored cursor,
     * rather than the root list's remembered opener key. */
    unsigned int page_key = active_engine_page_key();
#ifdef XPP_MENU_DYNAMIC
    if (!page_key) page_key = iq_page_key();
#endif
    if (args[3] == MENUCOM_PROPERTY && ready && menu_open && args[2] == page_key && page_key) {
        unsigned int key = cursor_key();
#ifdef XPP_MENU_DYNAMIC
        /* a dynamic page's first cursor query after its open: the row its initial() named */
        int d = dyn_of_table(*(volatile unsigned int *)menu_node);
        if (d >= 0 && dyn_initial[d] >= 0) {
            key = FM_Menu_dynamicRows[dyn_row_base((unsigned int)d) + (unsigned int)dyn_initial[d]].key;
            dyn_initial[d] = -1;
        }
#endif
        if (key != ROW_END) {
            args[0] = key;
            return 1;
        }
    }
#endif
    /* A detent temporarily replaces the node. The caller supplies the Q screen's ID. */
    return shown(args[3], &args[0], args[-1], args[2] == QUICK_SCREEN_ID);
}

/* The entry whose chooser or popup the menu node shows (menu_node +0 holds the
 * open table), or -1. */
static int open_entry(void)
{
    unsigned int table = *(volatile unsigned int *)menu_node;
    int e = table_index(table, xpp_menu_choosers, entries);
    if (e >= 0) return e;
    e = table_index(table, xpp_menu_quick, entries);
    if (e >= 0) return e;
    e = table_index(table, xpp_menu_setup_options, entries);
    return e >= 0 ? e : table_index(table, xpp_menu_custom_save_options, entries < CUSTOM_SAVE_ENTRIES ? entries : CUSTOM_SAVE_ENTRIES);
}

/* The entry whose table the node shows, and whether its saved value is the one
 * a DISP/BACK must return. Stock pops the node back to the parent table before
 * bank_snapshot(1) copies settings bank 0 back, and opening such a table does
 * not save the bank, so the entry and the value from its first frame are
 * remembered here. A list page clears them again, so an entry whose popup was
 * closed with MENU/OK is not restored later. */
static int shown_entry = -1;
static int restore_pending;
/* The entry whose popup closed before its checkpoint came: in a full card, MENU/OK pops the
 * popup and stock applies on the list page before bank_snapshot(0). Committed by that op 0;
 * DISP/BACK (op 1), a newly shown popup or a refresh drops it. */
static int closed_entry = -1;
#ifdef XPP_MENU_DYNAMIC
/* The same for a dynamic page's item row (xpp_menu_dynamic .item): the slot whose popup was shown, its value then. */
static int dyn_shown_slot = -1, dyn_restore_pending;
static unsigned int dyn_saved_value;

/* The native I.Q. popup pops its menu node on BACK/LEFT. Restore the
 * uncommitted dynamic value before stock changes that node. */
static void dyn_cancel_popup(void)
{
    int slot = dyn_open_item();
    if (slot >= 0 && slot == dyn_shown_slot && dyn_restore_pending) {
        dyn_restore_pending = 0;
        dyn_item_set(slot, dyn_saved_value);
    }
}
#endif

#ifdef XPP_MENU_MOVIE_POSITION
/* `table` is open. When it is one of the two MOVIE SETTING lists, the popups of the rows both show take its screen
 * and go back to it. Returns the table the rows are indexed by (index_stock_values): the still menu's. */
static unsigned int home_movie_popups(unsigned int table)
{
    const struct xpp_menu_stock_list *still = list_of(XPP_MENU_SETUP_MOVIE);
    const struct xpp_menu_stock_list *movie = list_of(XPP_MENU_SETUP_MOVIE_POSITION), *open;
    unsigned int e;
    if (!still || (table != (unsigned int)still->table && table != (unsigned int)movie->table)) return table;
    open = table == (unsigned int)movie->table ? movie : still;
    movie_list_open = open == movie ? XPP_MENU_SETUP_MOVIE_POSITION : XPP_MENU_SETUP_MOVIE;
    for (e = 0; e < entries; ++e)
        if (setup_of(e) == XPP_MENU_SETUP_MOVIE) {
            xpp_menu_setup_options[e].index = (unsigned short)open->popup.index;
            xpp_menu_setup_options[e].parent = (unsigned int)open->table;
        }
    return (unsigned int)still->table;
}
#endif

static void publish_stock_values(unsigned int table)
{
    unsigned int i, link;
    for (i = 0; i < stock_value_list_count; ++i) {
        if (stock_value_lists[i].table != table) continue;
        for (link = stock_value_lists[i].first; link && link <= entries;) {
            unsigned int e = link - 1;
            if (!values_shown[catalog_of[e]]) show_values(e);
            link = stock_value_next[e];
            if (link <= e + 1) break;
        }
        stock_value_lists[i].first = 0;
        return;
    }
}

/* An engine page that stock opened without the key step: its item rows' tables. The key step fills them when its
 * MENU/OK or RIGHT opens the page (refresh_page) or a row's popup (show_values). On the X-Pro3 2.00 SET UP tab
 * neither press reached it (camera, 2026-12-04: a FujiMod page under SET UP opened, its rows' popups stayed
 * empty and did not open, with ui mode SETUP_REC and the menu open). Stock asks for the page rows' shown values
 * while it draws the page, so fill them here; stock's own MENU/OK or RIGHT then opens a row's popup. */
static void show_page_values(unsigned int table)
{
    unsigned int p, e;
    for (p = 0; p < page_count; ++p) {
        if (table != (unsigned int)&xpp_menu_pages[p]) continue;
        for (e = xpp_entries; e < entries; ++e)
            if (!values_shown[catalog_of[e]] && page_of(e) == (int)p && item_visible(item(e))) (void)show_values(e);
        return;
    }
}

/* The items Q's slots show: their values are filled when their own table
 * opens, which the Q screen never does (a slot assigned in an earlier session,
 * or retired_default's): fill them once each time Q opens, before its tiles
 * are drawn. */
static unsigned char quick_values_seen;
static void show_quick_values(void)
{
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    int on_quick = ready && !refused && ui_mode == MODE_REC && node[1] == QUICK_SCREEN_ID;
    unsigned int slot;
    if (on_quick && !quick_values_seen)
        for (slot = 0; slot < Q_PROPERTIES; ++slot) {
            int e = quick_owner(slot);
            if (e >= 0 && !values_shown[e]) (void)show_values((unsigned int)e);
        }
    quick_values_seen = (unsigned char)on_quick;
}

static void note_open(void)
{
    int e;
    unsigned int table = *(volatile unsigned int *)menu_node;
    prepare();
    if (xpp_menu_stock_prepare) xpp_menu_stock_prepare();
    if (ready && !refused) {
#ifdef XPP_MENU_MOVIE_POSITION
        publish_stock_values(home_movie_popups(table));
#else
        publish_stock_values(table);
#endif
        show_page_values(table);
    }
    show_quick_values();
#ifdef XPP_MENU_DYNAMIC
    e = dyn_open_item();
    if (e < 0) dyn_restore_pending = 0;
    else if (e != dyn_shown_slot || !dyn_restore_pending) {
        dyn_shown_slot = e;
        dyn_saved_value = dyn_item_get(e);
        dyn_restore_pending = 1;
    }
#endif
    e = open_entry();
    /* An item's own popup (its option, chooser or Q table) opened before anything showed its values, as a
     * SET UP row's (QUICK START) does, or while another row of its value list holds the slots: fill its rows and
     * texts now, before stock draws them. */
    if (e >= 0 && ready && !refused &&
        (!values_shown[catalog_of[e]] || values_holder[catalog_of[e]] != e + 1))
        (void)show_values((unsigned int)e);
    if (e < 0) {
        if (restore_pending) {
            closed_entry = shown_entry;
            restore_pending = 0;
        }
        return;
    }
    if (e != shown_entry || !restore_pending) {
        closed_entry = -1;
        shown_entry = e;
        /* A native value getter can reenter through setp_check_dependencies. */
        restore_pending = 1;
        save_value((unsigned int)e);
    }
}

/* bank_snapshot(0) saves settings bank 0 when a chooser or popup opens;
 * bank_snapshot(1) copies the bank back on DISP/BACK. The value of the entry
 * whose table was open follows the same rule; entries that are not open are
 * left alone. */
int bank_snapshot_hook(unsigned int *args)
{
    unsigned int e, operation = args[0];
    int open;
    if (!menu_mode()) return 0;
    prepare();
    if (xpp_menu_stock_prepare) xpp_menu_stock_prepare();
    if (xpp_menu_stock_checkpoint) xpp_menu_stock_checkpoint(operation);
    if (recipes_xpp_checkpoint) recipes_xpp_checkpoint(operation);
    if (xpp_menu_bank_note) xpp_menu_bank_note(operation);
    if (operation == 0) {
        if (fn_commit_slot && xpp_menu_stock_fn_committed)
            xpp_menu_stock_fn_committed(fn_commit_slot - 1);
        fn_commit_slot = 0;
        /* A checkpoint while an entry's popup has been shown is MENU/OK accepting its value;
         * the checkpoint when the menu or a popup opens comes before the popup's first frame. */
        open = open_entry();
        if (open < 0 && restore_pending) open = shown_entry;
        if (restore_pending && open >= 0) commit_value((unsigned int)open);
        else if (open < 0 && closed_entry >= 0) commit_value((unsigned int)closed_entry);
        closed_entry = -1;
        for (e = 0; e < entries; ++e) save_value(e);
        if (checkpoint_mode()) record_checkpoint();
        else checkpoint_valid = 0;
        restore_pending = 0;
    } else if (operation == 1) {
        fn_commit_slot = 0;
        closed_entry = -1;
        if (checkpoint_valid && checkpoint_mode()) {
            restore_fn_checkpoint();
#ifdef FM_XT20_STOCK_MENU
            for (e = 0; e < entries; ++e) xpp_menu_q_owned[e] = checkpoint_quick_owners[e];
#endif
        }
        open = open_entry();
        if (open < 0 && restore_pending) open = shown_entry;
        restore_pending = 0;
        if (open >= 0) restore_value((unsigned int)open);
    }
    return 0;
}

/* X-Processor Pro draws mod text by converting OSD objects in osd_line_object_draw; X-Processor 4
 * answers the UILIB text resolver instead (xp4/text.c), so none of this object code is built there. */
#ifndef XP4_TARGET
/* A Q tile carries an icon, so its object has no font: zero sizes draw no text.
 * Borrow the menu title's style (size 30, as the stock title objects carry) in white.
 * Object style word 5 is alpha in the low byte and RGB above it. */
#define STYLE_COLOR(r, g, b, a) ((unsigned int)(r) << 24 | (unsigned int)(g) << 16 | (unsigned int)(b) << 8 | (unsigned int)(a))
static const unsigned int tile_style[STYLE_WORDS] = {
    30 << 16,                    /* +0x28: font size 30 in the upper halfword, none below it */
    0x1e, 0x1e,                  /* +0x2c, +0x30: the other font size words */
    0, 0xf,                      /* +0x34, +0x38 */
    STYLE_COLOR(0xff, 0xff, 0xff, 100),   /* +0x3c: white, alpha 100 */
};
enum { DIM_RGB = 0x80808000u };   /* draw_label's dim: mid gray, readable on the white selected band and the black rows */
enum { TILE_STYLE_COLOUR = 5, SELECTED_TILE_COLOUR = STYLE_COLOR(0, 0, 0, 100) };

/* The highlight is drawn behind the tile's own object, so pick dark text for the
 * slot under the Q cursor: tiles sit on a 4 x 4 grid of 160 x 96 cells. The
 * menu node holds the table ID at +4 and the cursor at +8. */
static int tile_selected(unsigned int object)
{
#ifdef FM_XT20_STOCK_MENU
    const volatile short *origin = (const volatile short *)(object + OBJECT_TEXT_ORIGIN);
    unsigned int x = (unsigned int)(origin[0] + origin[2]);
    unsigned int y = (unsigned int)(origin[1] + origin[3]);
    unsigned int slot = y / 96 * 4 + x / 160;
#else
    volatile unsigned short *center = (volatile unsigned short *)(object + OBJECT_CENTER);
    unsigned int slot = center[1] / 96 * 4 + center[0] / 160;
#endif
    return *(volatile unsigned int *)(menu_node + 4) == QUICK_SCREEN_ID
        && *(volatile unsigned int *)(menu_node + 8) == slot;
}

#ifdef FM_XT20_STOCK_MENU
static int quick_text_slot(unsigned int word)
{
    unsigned int index = (word & 0xfffu) - XPP_MENU_ENTRIES;
    return ready && (word & ICON_MASK) == ICON_TAG && index < xpp_menu_values_used ?
        (int)index : -1;
}

int FM_XppMenu_quickIsLiveSummary(unsigned int word)
{
    int index = quick_text_slot(word);
    if (index < 0 || !quick_replacement || !quick_replacement->live_summary) return 0;
    unsigned int e = value_entry[index];
    return e < xpp_entries && entry(e) == quick_replacement->entry;
}

const char *FM_XppMenu_quickText(unsigned int word, unsigned int *art)
{
    int index = quick_text_slot(word);
    *art = 0;
    if (index < 0) return 0;
    unsigned int e = value_entry[index], value = index - value_base[e];
    if (is_item(e)) {
        *art = item(e)->icon_resource;
        if (item(e)->quick_value_text) return item(e)->quick_value_text(item(e), value);
    } else {
        *art = entry(e)->quick_summary_icon;
        if (entry(e)->quick_value_text) return entry(e)->quick_value_text(value);
    }
    return labels[index + XPP_MENU_ENTRIES];
}

unsigned int FM_XppMenu_quickBadge(unsigned int word)
{
    int index = quick_text_slot(word);
    if (index < 0) return 0;
    unsigned int e = value_entry[index];
    if (!is_item(e)) return entry(e)->quick_summary_icon;
    return item(e)->icon_resource_fn ? item(e)->icon_resource_fn(item(e)) : item(e)->icon_resource;
}

unsigned int FM_XppMenu_singleLine(char *out, unsigned int capacity, const char *text)
{
    unsigned int length = 0;
    if (!capacity) return 0;
    while (length + 1u < capacity && text[length]) {
        char ch = text[length];
        out[length++] = ch == '\n' || ch == '\r' || ch == '\t' ? ' ' : ch;
    }
    out[length] = 0;
    return length;
}
#endif

#endif

/* Whether size bytes at address lie inside linked mod storage. */
static int in_mod_regions(unsigned int address, unsigned int size)
{
    unsigned int low = (unsigned int)__x70mod_region_start, high = (unsigned int)__x70mod_region_end;
    if (address >= low && high - low >= size && address <= high - size) return 1;
    low = (unsigned int)__x70mod_data_region_start;
    high = (unsigned int)__x70mod_data_region_end;
    if (address >= low && high - low >= size && address <= high - size) return 1;
    low = (unsigned int)__xpp_extension_storage_start;
    const unsigned int bytes = (unsigned int)__xpp_extension_storage_size;
    return address >= low && bytes >= size && address - low <= bytes - size;
}

/* The text of an XPP_MENU_TEXT declaration whose address is word, or 0. Stock
 * message and icon words never lie in the mod's regions (a const declaration
 * links into the data region on a target that has one), and the magic word
 * guards against any other address there. */
static const char *declared_text(unsigned int word)
{
    const struct xpp_menu_text *text;
    word -= XPP_DECLARED_TEXT_BIAS;
    text = (const struct xpp_menu_text *)word;
    if ((word & 3) || !in_mod_regions(word, sizeof *text)) return 0;
    if (text->magic == XPP_MENU_TEXT_MAGIC || text->magic == XPP_MENU_ICON_TEXT_MAGIC) return text->text;
    if (text->magic == X70_TEXT_RESOURCE_MAGIC && in_mod_regions(word, sizeof(struct x70_text_resource))) {
        const struct x70_text_resource *resource = (const struct x70_text_resource *)word;
        return resource->text ? resource->text : (resource->text_fn ? resource->text_fn(resource) : 0);
    }
    return 0;
}

#ifndef XP4_TARGET
typedef int osd_line_object_draw_fn(unsigned int);
void osd_line_object_draw_hook_stock(void);   /* defined by FM_HOOK_ENTRY_ARGS below */
/* menu-theme/xpp: 1 when it drew the object (its stock result in *drawn), 0 to let stock draw it. */
extern int xpp_menu_theme_draw(unsigned int object, unsigned int caller, int *drawn) __attribute__((weak));
int xpp_menu_draw_object(unsigned int object);

extern const unsigned int rec_film_sprite_object[] __attribute__((weak));
#ifdef FM_XT20_STOCK_MENU
extern const unsigned int menu_page_sprite_template[];
#endif
extern unsigned int icon_width(unsigned int), icon_height(unsigned int), icon_kind(unsigned int);

enum {
    ART_OBJECT_WORDS = 0x54 / 4, ART_X = 0x10 / 2, ART_Y = 0x12 / 2, ART_DX = 0x14 / 2, ART_DY = 0x16 / 2,
    ART_W = 0x18 / 2, ART_H = 0x1a / 2, ART_GROUP = 0x38 / 4, ART_COLOR = 0x3c / 4, TEXT_BOX_W = 0x18 / 2,
};

static int draw_menu_styled(unsigned int object, unsigned int caller)
{
    int drawn;
    if (!xpp_menu_theme_draw || !xpp_menu_theme_draw(object, caller, &drawn)) return xpp_menu_draw_object(object);
    return drawn;
}

/* Stock consumes this art object during the synchronous UI draw. */
static int draw_label_art(unsigned int caller, const unsigned int *template, unsigned int icon,
                           short x, short y, short dx, short dy, short width, short height,
                           unsigned int color, unsigned int group)
{
    union {
        unsigned int words[ART_OBJECT_WORDS];
        short halves[ART_OBJECT_WORDS * 2];
    } art;
    unsigned int i;
    for (i = 0; i < ART_OBJECT_WORDS; ++i) art.words[i] = template[i];
    art.words[1] = icon;
    art.halves[ART_X] = x;
    art.halves[ART_Y] = y;
    art.halves[ART_DX] = dx;
    art.halves[ART_DY] = dy;
    art.halves[ART_W] = width;
    art.halves[ART_H] = height;
    art.words[ART_GROUP] = group;
    art.words[ART_COLOR] = color;
    return draw_menu_styled((unsigned int)&art, caller);
}

#ifdef FM_XT20_STOCK_MENU
extern unsigned int osd_measure_text(unsigned int resource, const char *text, unsigned int encoding,
                                      unsigned int height, unsigned int width, unsigned short *advance);

static int draw_quick_text(unsigned int object, unsigned int caller, const char *text, unsigned int icon)
{
    enum { CELL_PITCH = 160, VALUE_WIDTH = 116, WIDTH_LIMIT = 0x1c / 2, TEXT_ALIGNMENT = 0x20 / 4 };
    const unsigned int *stock = (const unsigned int *)object;
    const short *bounds = (const short *)object;
    char caption[LINE_CAPACITY];
    union {
        unsigned int words[ART_OBJECT_WORDS];
        short halves[ART_OBJECT_WORDS * 2];
    } value;
    unsigned int font = XPP_QUICK_TEXT_SIZE;
    unsigned short width = 0;
    unsigned int prefix = 0, icon_height_px = 0;
    unsigned int color = tile_selected(object) ? SELECTED_TILE_COLOUR : tile_style[TILE_STYLE_COLOUR];
    int center_x = (bounds[ART_X] + bounds[ART_DX]) / CELL_PITCH * CELL_PITCH + CELL_PITCH / 2;
    /* The Q artwork origin is one line pitch above the value area. */
    int center_y = bounds[ART_Y] + bounds[ART_DY] + DEFAULT_LINE_PITCH * 3 / 2;

    FM_XppMenu_singleLine(caption, sizeof caption, text);
    osd_measure_text(0, caption, 0, font, font, &width);
    if (width > VALUE_WIDTH) {
        font = font * VALUE_WIDTH / width;
        if (font < 2) font = 2;
        osd_measure_text(0, caption, 0, font, font, &width);
    } else if (icon >> 24 == 0xffu && icon_kind(icon) == 1 &&
               (icon_height_px = icon_height(icon)) != 0) {
        unsigned int scaled = icon_width(icon) * XPP_QUICK_TEXT_ICON_HEIGHT / icon_height_px;
        if (scaled && width + scaled + XPP_QUICK_TEXT_GAP <= VALUE_WIDTH)
            prefix = scaled + XPP_QUICK_TEXT_GAP;
    }
    if (width > VALUE_WIDTH) width = VALUE_WIDTH;
    int x = center_x - (int)(width + prefix) / 2;
    if (prefix)
        draw_label_art(caller, menu_page_sprite_template, icon, x,
                       center_y - XPP_QUICK_TEXT_ICON_HEIGHT / 2,
                       0, 0, prefix - XPP_QUICK_TEXT_GAP, XPP_QUICK_TEXT_ICON_HEIGHT,
                       color, stock[ART_GROUP]);

    memcpy(value.words, stock, sizeof value.words);
    value.words[OBJECT_TYPE / 4] = TEXT_OBJECT;
    value.words[OBJECT_TEXT / 4] = (unsigned int)caption;
    value.halves[ART_X] = x + (int)prefix;
    value.halves[ART_Y] = center_y - (int)font / 2;
    value.halves[ART_DX] = value.halves[ART_DY] = 0;
    value.halves[ART_W] = width;
    value.halves[ART_H] = font;
    value.halves[WIDTH_LIMIT] = VALUE_WIDTH;
    value.words[TEXT_ALIGNMENT] = 0;
    value.words[OBJECT_STYLE / 4] = font << 16;
    value.words[OBJECT_STYLE / 4 + 1] = font;
    value.words[OBJECT_STYLE / 4 + 2] = font;
    value.words[OBJECT_STYLE / 4 + 3] = 0;
    value.words[OBJECT_STYLE / 4 + 4] = 0xf;
    value.words[ART_COLOR] = color;
    return xpp_menu_draw_object((unsigned int)&value);
}
#endif

static unsigned int declared_text_icon(unsigned int word)
{
    const struct xpp_menu_icon_text *caption;
    word -= XPP_DECLARED_TEXT_BIAS;
    if ((word & 3) || !in_mod_regions(word, sizeof *caption)) return 0;
    caption = (const struct xpp_menu_icon_text *)word;
    return caption->label.magic == XPP_MENU_ICON_TEXT_MAGIC ? caption->icon : 0;
}

/* The row icon the Fn chooser (word 1) and the Q assignment/value list (word 4) keep
 * beside the caption, and a mod caption's declared icon. */
unsigned int xpp_menu_row_icon(const void *table, const void *resource)
{
    const struct menu_resource *record = resource;
    unsigned int icon;
    if (!record) return 0;
    icon = declared_text_icon(record->words[2]);
    if (!icon && table == (const void *)setup_func_set_table) icon = record->words[1];
    if (!icon && table == (const void *)quick_menu_item_table) icon = record->words[4];
    return (icon >> 24) == 0xffu ? icon : 0;
}

/* The icon a row's item or entry declares, for a row whose record word does not
 * carry one (a page item's row in the Fn chooser). */
unsigned int xpp_menu_row_key_icon(const void *table, unsigned int key)
{
    const struct xpp_menu_item *owned;
    unsigned int e, icon = 0;
    if (!ready || !key) return 0;
    owned = xpp_menu_item_of_row_key(key);
    if (owned && owned->icon_resource) return owned->icon_resource;
    for (e = 0; e < entries; ++e)
        if (entry(e) && entry_item(e) == key) {
            icon = table == (const void *)setup_func_set_table ? entry(e)->fn_icon :
                entry(e)->quick_list_icon;
            break;
        }
    return (icon >> 24) == 0xffu ? icon : 0;
}

/* The icon a mod's row on the BKT SETTING page begins with, as stock's rows there do; 0 for any other row. */
unsigned int xpp_menu_bkt_row_icon(unsigned int key)
{
    const struct xpp_menu_item *owned = ready && key ? xpp_menu_item_of_row_key(key) : 0;
    if (!owned || !owned->parent || owned->parent->list != XPP_MENU_SETUP_BKT) return 0;
    return owned->icon_resource_fn ? owned->icon_resource_fn(owned) : owned->icon_resource;
}

/* Reserve the native glyph slot and draw the icon in its label's compositor group. */
static int draw_icon_label(unsigned int object, unsigned int caller, unsigned int icon, int dim)
{
    enum { SLOT_W = 36, SLOT_H = 27, INSET = 3, ADVANCE = 40 };
#ifdef FM_XT20_STOCK_MENU
    const unsigned int *template = menu_page_sprite_template;
#else
    const unsigned int *template = rec_film_sprite_object;
#endif
    volatile short *origin = (volatile short *)(object + OBJECT_TEXT_ORIGIN);
    volatile short *box = (volatile short *)object + TEXT_BOX_W;
    volatile unsigned int *color = (volatile unsigned int *)(object + OBJECT_STYLE) + TILE_STYLE_COLOUR;
    unsigned int width, height, saved = *color;
    short x = origin[0], w = box[0];
    int value_cell = 0;
    int drawn;
#ifdef FM_XT20_STOCK_MENU
    /* Match the stock list's 150-pixel value column, which shows a standalone
     * pictogram for settings with artwork. The wider chooser shows the name too. */
    value_cell = x == 468 && w == 150;
#endif
    if (dim) *color = (saved & 0xff) | DIM_RGB;
    if (!template || icon >> 24 != 0xffu || icon_kind(icon) != 1 ||
        !(width = icon_width(icon)) || !(height = icon_height(icon))) {
        drawn = draw_menu_styled(object, caller);
    } else {
        if (width == 80 && height == 48) {
            /* A stock Q badge: its 53x40 plate fills the slot, not its canvas. */
            width = 54;
            height = 33;
        } else if (width * SLOT_H > height * SLOT_W) {
            height = (height * SLOT_W + width / 2) / width;
            width = SLOT_W;
        } else {
            width = (width * SLOT_H + height / 2) / height;
            height = SLOT_H;
        }
        if (!value_cell) {
            origin[0] = (short)(x + ADVANCE);
            if (w > ADVANCE) box[0] = (short)(w - ADVANCE);
            drawn = draw_menu_styled(object, caller);
            origin[0] = x;
            box[0] = w;
        }
        int art_drawn = draw_label_art(caller, template, icon, x + INSET + (SLOT_W - (int)width) / 2,
                                       origin[1] + (box[1] - (int)height) / 2, origin[2], origin[3],
                                       (short)width, (short)height, *color, ((const unsigned int *)object)[ART_GROUP]);
        if (value_cell) drawn = art_drawn;
    }
    *color = saved;
    return drawn;
}

#ifdef XPP_MENU_DYNAMIC
/* Row icons on dynamic pages (struct xpp_menu_dynamic .icon; the X70's row icon column, recipes enroll_icons).
 * A dynamic row's label is the XPP_MENU_TEXT dyn_labels[slot], so the label draw names its page and row; the page's
 * icon(row) is asked there, at every draw (nothing cached: a reload or reorder cannot leave a stale icon). The icon
 * is one stock art object (a copy of rec_film_sprite_object 0x27b0464: type 7, 36x36, no clip) left of the label's
 * text, centered on the label line, in the label's color (the band's black, gray when dimmed); the label moves right by the
 * column. Both go through menu-theme like the label (same caller), so a theme recolors the icon with its row. One
 * 0x54-byte temporary object; the art is the icon's own (a FILM ICONS pack answers its id). */
/* Text-only dynamic pages also work on targets without a verified sprite template.
 * Icon columns require the target to supply this optional native object. */
enum {
    DYN_ICON_SIZE = 36,            /* the films' 36x36 picker icons */
    /* Canvas 640 wide (the 720-pixel panel is 1.125 x): the label's text starts at its box x 120, the band at x 106.
     * The icon sits at 108..144 (box x - 12) and the text moves 30 right (to 150, a 6-pixel gap), so a long label,
     * which stock condenses to about 310 pixels whatever its box (emulator: neither the box width nor the size words
     * change that), still ends before the value column (x 468): a 44-pixel shift ran long names into the counts. */
    DYN_ICON_LEFT = 12, DYN_ICON_COLUMN = 30,
    /* A list row label is a text object with a 330x32 box at (120, 68 + 48 k); the band is 42 high at 63 + 48 k
     * (emulator object trace of RECIPES, x100f-212), so the icon's top is the box's top - 2: both centered on y 84. */
    DYN_ICON_ABOVE = 2,
    /* Only the list's row-label draws get the column (menu-theme's LABEL span, the target's
     * XPP_MENU_ROW_LABEL_CALLERS return addresses): the same label word is also drawn invisibly over the tab
     * rail (alpha 0), which must stay as it is. A target without the span draws no row icon column. */
    DYN_LABEL_CALLER_LO = XPP_MENU_ROW_LABEL_CALLER_LO, DYN_LABEL_CALLER_HI = XPP_MENU_ROW_LABEL_CALLER_HI,
    ART_COLOUR = 0x3c / 4,   /* the art object's other fields: the enum above draw_menu_styled */
};
volatile unsigned int xpp_menu_dynamic_icons;   /* tests: row icons drawn */
/* The row icon column of a dynamic label word: 0 none, else 1 with *icon its icon (0: an empty column). */
static int dyn_label_icon(unsigned int word, unsigned int caller, unsigned int *icon)
{
    const struct xpp_menu_dynamic *page;
    unsigned int row, slot, answer;
    int d;
    if (!rec_film_sprite_object || !dyn_pages || caller < DYN_LABEL_CALLER_LO || caller >= DYN_LABEL_CALLER_HI || word < (unsigned int)&dyn_labels[0] || word >= (unsigned int)&dyn_labels[DYN_ROWS] ||
        (word - (unsigned int)&dyn_labels[0]) % sizeof dyn_labels[0]) return 0;
    slot = (word - (unsigned int)&dyn_labels[0]) / sizeof dyn_labels[0];
    d = dyn_page_of_slot((int)slot, &row);
    if (d < 0 || !(page = dyn((unsigned int)d))->icon) return 0;
    answer = page->icon(row);
    if (answer == XPP_MENU_DYN_NO_ICON_COLUMN) return 0;
    *icon = answer >> 24 == 0xff ? answer : 0;
    return 1;
}
/* Draw the converted label `object` (text set) after its icon, the label shifted by the column; every field back. */
static int dyn_icon_label(unsigned int object, unsigned int caller, unsigned int icon, int dim)
{
    volatile short *origin = (volatile short *)(object + OBJECT_TEXT_ORIGIN);
    volatile short *box = (volatile short *)object + TEXT_BOX_W;
    volatile unsigned int *color = (volatile unsigned int *)(object + OBJECT_STYLE) + TILE_STYLE_COLOUR;
    unsigned int saved = *color;
    short x = origin[0], y = origin[1], w = box[0];
    int drawn;
    if (dim) *color = (saved & 0xff) | DIM_RGB;
    if (icon) {
        draw_label_art(caller, rec_film_sprite_object, icon, x + origin[2] - DYN_ICON_LEFT,
                       y + origin[3] - DYN_ICON_ABOVE, 0, 0, DYN_ICON_SIZE, DYN_ICON_SIZE, *color,
                       rec_film_sprite_object[ART_GROUP]);
        ++xpp_menu_dynamic_icons;
    }
    origin[0] = (short)(x + DYN_ICON_COLUMN);
    if (w > DYN_ICON_COLUMN) box[0] = (short)(w - DYN_ICON_COLUMN);   /* the box keeps its right edge */
    drawn = draw_menu_styled(object, caller);
    origin[0] = x;
    box[0] = w;
    *color = saved;
    return drawn;
}
#endif

/* The stock drawer consumes the mutable OSD object's resource at +4. Keep the
 * substitution scoped to this synchronous draw, as draw_lines scopes text and
 * origin changes below; no stock setting or cached resource ID is rewritten.
 */
static __attribute__((noinline)) int draw_stock_resource(unsigned int object, unsigned int replacement,
                                                        unsigned int caller)
{
    volatile unsigned int *resource = (volatile unsigned int *)(object + OBJECT_RESOURCE);
    unsigned int saved = *resource;
    int result;
    *resource = replacement;
    if (!caller || !xpp_menu_theme_draw || !xpp_menu_theme_draw(object, caller, &result))
        result = xpp_menu_draw_object(object);
    *resource = saved;
    return result;
}

/* A text object draws one line, at the origin the stock body reads from the
 * object's +0x10/+0x12 halfwords at entry (osd_line_object_draw 0x23b7098 and
 * 0x23b70a0: ldrh from +0x10 and +0x12, then passed to the glyph draw at
 * 0x23b4008 as its x and y). The +0x18/+0x1a pair holds the message and icon
 * objects' position instead. Draw each line of text as its own text, every
 * line one pitch lower, then put the object's text and origin back. A string
 * with '\n' is split here; lines longer than the buffer are cut. */
static int draw_lines(unsigned int object, const char *text)
{
    static char line[LINE_CAPACITY];
    volatile unsigned short *origin = (volatile unsigned short *)(object + OBJECT_TEXT_ORIGIN);
    volatile unsigned int *pointer = (volatile unsigned int *)(object + OBJECT_TEXT);
    unsigned short y = origin[1];
    unsigned int pitch = *(volatile unsigned short *)(object + OBJECT_LINE_PITCH);
    unsigned int saved = *pointer, row = 0, n;
    int result = 0;
    if (!pitch) pitch = DEFAULT_LINE_PITCH;
    for (;;) {
        for (n = 0; text[n] && text[n] != '\n'; ++n)
            if (n < LINE_CAPACITY - 1) line[n] = text[n];
        line[n < LINE_CAPACITY - 1 ? n : LINE_CAPACITY - 1] = 0;
        origin[1] = (unsigned short)(y + row * pitch);
        *pointer = (unsigned int)line;
        result = FM_ENTRY_ARGS_STOCK(osd_line_object_draw_hook, osd_line_object_draw_fn)(object);
        if (!text[n]) break;
        text += n + 1;
        ++row;
    }
    origin[1] = y;
    *pointer = saved;
    return result;
}

/* Stock consumes a text object's fields during its draw and copies the
 * supplied characters to its own message storage. Restore the caller's object
 * before returning, including when another stock screen never draws it again. */
static int FM_Menu_drawCustomText(unsigned int object, unsigned int caller, unsigned int word,
                            const char *text, int icon, int lines, int dim, unsigned int prefix_icon)
{
    volatile unsigned char *type = (volatile unsigned char *)(object + OBJECT_TYPE);
    volatile unsigned int *pointer = (volatile unsigned int *)(object + OBJECT_TEXT);
    volatile unsigned int *style = (volatile unsigned int *)(object + OBJECT_STYLE);
    unsigned char saved_type = *type;
    unsigned int saved_text = *pointer, saved_style[STYLE_WORDS];
    unsigned int i;
    int drawn;
#ifdef XPP_MENU_DYNAMIC
    unsigned int row_icon;
#else
    (void)word;
#endif

    if (icon) {
        for (i = 0; i < STYLE_WORDS; ++i) {
            saved_style[i] = style[i];
            style[i] = tile_style[i];
        }
        if (tile_selected(object)) style[TILE_STYLE_COLOUR] = SELECTED_TILE_COLOUR;
    }
    *type = TEXT_OBJECT;
    *pointer = (unsigned int)text;
    if (lines) {
        volatile unsigned short *origin = (volatile unsigned short *)(object + OBJECT_TEXT_ORIGIN);
        unsigned short y = origin[1];
        if (icon) origin[1] = (unsigned short)(y - DEFAULT_LINE_PITCH / 2);
        drawn = draw_lines(object, text);
        origin[1] = y;
    } else if (prefix_icon) {
        drawn = draw_icon_label(object, caller, prefix_icon, dim);
#ifdef XPP_MENU_DYNAMIC
    } else if (!icon && dyn_label_icon(word, caller, &row_icon)) {
        drawn = dyn_icon_label(object, caller, row_icon, dim);
#endif
    } else {
        unsigned int color = style[TILE_STYLE_COLOUR];
        if (dim) style[TILE_STYLE_COLOUR] = (color & 0xff) | DIM_RGB;
        if (!xpp_menu_theme_draw || !xpp_menu_theme_draw(object, caller, &drawn))
            drawn = xpp_menu_draw_object(object);
        if (dim) style[TILE_STYLE_COLOUR] = color;
    }
    *pointer = saved_text;
    *type = saved_type;
    if (icon)
        for (i = 0; i < STYLE_WORDS; ++i) style[i] = saved_style[i];
    return drawn;
}

#ifdef FM_XT20_STOCK_MENU
extern unsigned int FM_Framing_menuValueIcon(void) __attribute__((weak));
extern const volatile unsigned int assignment_osd_page;
extern const char setup_funcbtn_set_table[], fn_overview_assignment_objects[];

/* The native overview draws three message objects per assignment (normal,
 * disabled and selected). Use the current owner of that exact button and
 * retain the native object's position, color and compositor group. */
static int FM_Menu_drawFnOverviewAssignment(unsigned int object, unsigned int caller, unsigned int *result)
{
    enum {
        OBJECT_SIZE = ART_OBJECT_WORDS * sizeof(unsigned int),
        BUTTON_STRIDE = XPP_FN_OVERVIEW_BUTTON_OBJECTS * OBJECT_SIZE, STATES = 3,
        BOX_WIDTH = 83, LINE_HEIGHT = 12, FONT_SIZE = 12, LINE_CHARS = 12,
        ICON_WIDTH = 42, ICON_HEIGHT = 32,      /* where stock draws a function's font icon */
    };
    unsigned int offset = object - (unsigned int)fn_overview_assignment_objects;
    const unsigned int *stock = (const unsigned int *)object;
    const short *origin = (const short *)(object + OBJECT_TEXT_ORIGIN);
    const char *label;
    char title[XPP_MENU_LABEL + 1], *second = 0;
    union {
        unsigned int words[ART_OBJECT_WORDS];
        short halves[ART_OBJECT_WORDS * 2];
    } text;
    unsigned int i, icon, slot, font_size = FONT_SIZE;
    int e, x, y;

    if (offset >= FUNC_PROPERTIES * BUTTON_STRIDE || offset % OBJECT_SIZE ||
        offset % BUTTON_STRIDE >= STATES * OBJECT_SIZE || !ready || !menu_open || !menu_mode() ||
        *(const void *volatile *)menu_node != setup_funcbtn_set_table ||
        stock[OBJECT_TYPE / 4] != MESSAGE_OBJECT)
        return 0;
    slot = offset / BUTTON_STRIDE;
    e = func_owner(FUNC_PROPERTY + slot);
    if (e < 0) return 0;

    x = origin[0] + origin[2];
    y = origin[1] + origin[3];
    /* The cell holds one icon, as stock's own functions do. Only a function
     * without an icon shows its name there. */
    icon = is_item((unsigned int)e) ? item(e)->icon_resource : entry(e)->fn_icon;
    if (icon) {
        *result = (unsigned int)draw_label_art(caller, menu_page_sprite_template, icon, x, y - 1,
                                               0, 0, ICON_WIDTH, ICON_HEIGHT,
                                               stock[ART_COLOR], stock[ART_GROUP]);
        return 1;
    }

    label = xpp_menu_word_text(assignment_title_of((unsigned int)e));
    if (!label) label = labels[title_label((unsigned int)e)];
    for (i = 0; i < XPP_MENU_LABEL - 1 && label[i]; ++i) title[i] = label[i];
    title[i] = 0;
    if (i > LINE_CHARS) {
        unsigned int length = i, split = 0, longest = length;
        /* Balance the two lines at a word boundary, if one is near enough. */
        for (i = 1; i + 1 < length; ++i) {
            unsigned int remaining = length - i - 1;
            unsigned int width = i > remaining ? i : remaining;
            if (title[i] == ' ' && width < longest) {
                split = i;
                longest = width;
            }
        }
        if (!split || longest > (XPP_MENU_LABEL + 1) / 2) {
            /* Wrap an unusually long word without dropping a glyph. */
            split = length / 2;
            longest = length - split;
            for (i = length + 1; i > split; --i) title[i] = title[i - 1];
        }
        title[split] = 0;
        second = title + split + 1;
        if (longest > LINE_CHARS) font_size = FONT_SIZE * LINE_CHARS / longest;
    }

    for (i = 0; i < ART_OBJECT_WORDS; ++i) text.words[i] = stock[i];
    text.words[OBJECT_TYPE / 4] = TEXT_OBJECT;
    text.words[OBJECT_TEXT / 4] = (unsigned int)title;
    text.halves[ART_X] = (short)(x - 15);
    text.halves[ART_Y] = (short)(y + (second ? 4 : 10));
    text.halves[ART_DX] = text.halves[ART_DY] = 0;
    text.halves[ART_W] = BOX_WIDTH;
    text.halves[ART_H] = LINE_HEIGHT;
    text.words[OBJECT_STYLE / 4] = font_size << 16;
    text.words[OBJECT_STYLE / 4 + 1] = font_size;
    text.words[OBJECT_STYLE / 4 + 2] = LINE_HEIGHT;
    *result = (unsigned int)draw_menu_styled((unsigned int)&text, caller);
    if (second) {
        text.words[OBJECT_TEXT / 4] = (unsigned int)second;
        text.halves[ART_Y] += LINE_HEIGHT;
        *result = (unsigned int)draw_menu_styled((unsigned int)&text, caller);
    }
    return 1;
}

/* Stock draws the Fn title on every page but has current/total sprites only
 * for 1–9. Extend both fields with its existing digit and slash artwork.
 * Each button has its own title object and call site in each of stock's two
 * list renderers. All share one origin and type, and a frame draws only one. */
static int draw_extended_assignment_page(unsigned int object, unsigned int caller, unsigned int *result)
{
    enum {
        PAGE_X = 530, PAGE_Y = 15, PAGE_W = 60, PAGE_H = 30,
        PAGE_ONES_X = 19, PAGE_ZERO_X = 25,
        TOTAL_SLASH_X = 29, TOTAL_TENS_X = 43, TOTAL_ONES_X = 57,
        TOTAL_Y = 8, TOTAL_GLYPH_W = 14, TOTAL_GLYPH_H = 22,
        ROW_COUNT_WORD = 4,
    };
    const struct menu_table *table = (const struct menu_table *)setup_func_set_table;
    const volatile unsigned int *node = (const volatile unsigned int *)menu_node;
    const unsigned int *words = (const unsigned int *)object;
    const short *origin = (const short *)(object + OBJECT_TEXT_ORIGIN);
    unsigned int page, total, color, layer, total_x = PAGE_X;
    if (!ready || !menu_mode() || node[0] != (unsigned int)table ||
        words[OBJECT_TYPE / 4] != XPP_FN_ASSIGN_TITLE_TYPE || origin[0] != 90 || origin[1] != 15)
        return 0;
    total = (node[ROW_COUNT_WORD] + table->rows_per_page - 1) / table->rows_per_page;
    page = assignment_osd_page;
    if (total < 10 || total > 99 || page < 1 || page > total) return 0;
    color = words[ART_COLOR];
    layer = words[ART_GROUP];
    *result = (unsigned int)draw_menu_styled(object, caller);
    if (page >= 10) {
        draw_label_art(caller, menu_page_sprite_template, XPP_ASSIGN_PAGE_FIRST_ICON + page / 10 - 1,
                       PAGE_X, PAGE_Y, 0, 0, PAGE_W, PAGE_H, color, layer);
        if (page % 10)
            draw_label_art(caller, menu_page_sprite_template, XPP_ASSIGN_PAGE_FIRST_ICON + page % 10 - 1,
                           PAGE_X + PAGE_ONES_X, PAGE_Y, 0, 0, PAGE_W, PAGE_H, color, layer);
        else
            draw_label_art(caller, menu_page_sprite_template, XPP_ASSIGN_ZERO_ICON,
                           PAGE_X + PAGE_ZERO_X, PAGE_Y, 0, 0, 18, PAGE_H, color, layer);
        total_x += PAGE_ONES_X;
    }
    draw_label_art(caller, menu_page_sprite_template, XPP_ASSIGN_SLASH_ICON,
                   total_x + TOTAL_SLASH_X, PAGE_Y + TOTAL_Y, 0, 0, TOTAL_GLYPH_W, TOTAL_GLYPH_H, color, layer);
    draw_label_art(caller, menu_page_sprite_template, XPP_ASSIGN_ZERO_ICON + total / 10,
                   total_x + TOTAL_TENS_X, PAGE_Y + TOTAL_Y, 0, 0, TOTAL_GLYPH_W, TOTAL_GLYPH_H, color, layer);
    draw_label_art(caller, menu_page_sprite_template, XPP_ASSIGN_ZERO_ICON + total % 10,
                   total_x + TOTAL_ONES_X, PAGE_Y + TOTAL_Y, 0, 0, TOTAL_GLYPH_W, TOTAL_GLYPH_H, color, layer);
    return 1;
}

/* Stock's assignment captions begin with a font pictogram. The separate
 * icon words are used elsewhere (the assigned Fn value or Q editor grid).
 * Supply the pictogram for a mod caption in the chooser's native row box. */
static unsigned int assignment_caption_icon(unsigned int object, unsigned int word)
{
    const void *table = *(const void *volatile *)menu_node;
    const volatile short *origin = (const volatile short *)(object + OBJECT_TEXT_ORIGIN);
    unsigned int e;
    if (!ready || !menu_mode() || (table != setup_func_set_table && table != quick_menu_item_table) ||
        origin[0] != 103 || origin[1] < 68 || origin[1] > 404 || (origin[1] - 68) % 48)
        return 0;
    if ((word & TAG_MASK) == TAG) {
        e = word & 0xfff;
        if (e >= entries) return 0;
    } else {
        for (e = 0; e < entries && assignment_title_of(e) != word; ++e) {}
        if (e == entries) return 0;
    }
    if (is_item(e)) return item(e)->icon_resource;
    return table == setup_func_set_table ? entry(e)->fn_icon : entry(e)->quick_list_icon;
}
#endif

/* A tagged message, a Q tile, or an XPP_MENU_TEXT record can supply mod text. */
int osd_line_object_draw_hook(unsigned int *args)
{
    unsigned int object = args[0], word, index, prefix_icon = 0;
    volatile unsigned char *type;
    const char *text = 0, *c;
    int icon, lines = 0, dim = 0;
    if (refused) return 0;
    type = (volatile unsigned char *)(object + OBJECT_TYPE);
    word = *(volatile unsigned int *)(object + OBJECT_RESOURCE);
#ifdef FM_XT20_STOCK_MENU
    if (FM_Menu_drawFnOverviewAssignment(object, args[-1], &args[0])) return 1;
    if (draw_extended_assignment_page(object, args[-1], &args[0])) return 1;
    /* Keep the native stock picker artwork and show the active guide's
     * artwork on the SCREEN SET-UP list. */
    if (word >= XPP_SCREEN_FRAMING_FIRST_ICON && word <= XPP_SCREEN_FRAMING_LAST_ICON &&
        (*type == MESSAGE_OBJECT || *type == ICON_OBJECT) && FM_Framing_menuValueIcon &&
        xpp_menu_context_open(ui_mode, menu_open) &&
        *(const void *volatile *)menu_node == setup_show_table) {
        unsigned int art = FM_Framing_menuValueIcon();
        if (art) {
            args[0] = (unsigned int)draw_stock_resource(object, art, args[-1]);
            return 1;
        }
    }
#endif
    /* Q artwork remapping stays in REC's icon draw only. In particular, do
     * not serve extra enums at the generic live64 getter's shared return PC.
     * Native Q tiles are type-0x10 dynamic-resource objects, resolved to a
     * rectangle by stock drawing for icon IDs. The stock-choice registry has
     * its own readiness gate; no custom menu entries need to be registered.
     * Native getters reject invalid IDs; require equal size and GVFF kind.
     */
    if (ui_mode == 3 && *type == MESSAGE_OBJECT && xpp_menu_stock_q_icon &&
        *(volatile unsigned int *)(menu_node + 4) == QUICK_SCREEN_ID) {
        unsigned int replacement = xpp_menu_stock_q_icon(word);
        if (replacement && replacement != word && icon_kind(word) == 1 &&
            icon_kind(replacement) == 1 && icon_width(word) != 0 && icon_height(word) != 0 &&
            icon_width(replacement) == icon_width(word) && icon_height(replacement) == icon_height(word)) {
            args[0] = (unsigned int)draw_stock_resource(object, replacement, 0);
            return 1;
        }
    }
    /* The body-specific callback matches its native REC status objects.
     * Type 7 can scale the resource into a different-size box. Match the new
     * glyph to the stock resource's intrinsic size to preserve that scaling.
     */
    if (ui_mode == 3 && !menu_open && *type == 7 && xpp_menu_stock_rec_icon) {
        const volatile unsigned short *box = (const volatile unsigned short *)(object + OBJECT_CENTER);
        unsigned int replacement = xpp_menu_stock_rec_icon(word, box[0], box[1]);
        if (replacement && replacement != word && icon_kind(replacement) == 1 &&
            icon_kind(word) == 1 && icon_width(replacement) == icon_width(word) &&
            icon_height(replacement) == icon_height(word)) {
            args[0] = (unsigned int)draw_stock_resource(object, replacement, 0);
            return 1;
        }
    }
    index = word & 0xfff;
    icon = (word & ICON_MASK) == ICON_TAG;
    if (ready && ((word & TAG_MASK) == TAG || icon) && index < ALL_LABELS) {
        text = labels[index];
#ifdef FM_XT20_STOCK_MENU
        /* Text-valued quick settings use a fitted value on every tile. */
        if (icon && (*type == MESSAGE_OBJECT || *type == ICON_OBJECT) &&
            ui_mode == MODE_REC && menu_open &&
            *(volatile unsigned int *)(menu_node + 4) == QUICK_SCREEN_ID) {
            unsigned int art;
            const char *caption = FM_XppMenu_quickText(word, &art);
            if (caption) {
                args[0] = (unsigned int)draw_quick_text(object, args[-1], caption, art);
                return 1;
            }
        }
#endif
        {
            unsigned int stride = xpp_menu_long_title_stride;   /* read here, so it is linked for the tests */
            if (!icon && index < XPP_MENU_ENTRIES * stride && index % stride == 0 &&
                xpp_menu_long_titles[index / stride])
                text = xpp_menu_long_titles[index / stride];
        }
        if (menu_mode() && index < XPP_MENU_ENTRIES) {
            unsigned int e = index;
            if (e < entries && is_item(e) && item(e)->label_text) text = item(e)->label_text(item(e));
            /* Stock's rows of the BKT SETTING page begin with their mode's icon. */
            if (e < entries && is_item(e) && item(e)->parent && item(e)->parent->list == XPP_MENU_SETUP_BKT)
                prefix_icon = item(e)->icon_resource_fn ? item(e)->icon_resource_fn(item(e)) : item(e)->icon_resource;
        }
#ifdef XPP_MENU_DYNAMIC
        if (!icon && index >= XPP_MENU_ENTRIES + xpp_menu_values_used) {
            const char *whole = dyn_long_label(index);
            if (whole) text = whole;
        }
#endif
#ifdef XPP_MENU_DRAW_LABEL
        if (!icon && index >= XPP_MENU_ENTRIES && index < XPP_MENU_ENTRIES + xpp_menu_values_used) {
            unsigned int e = value_entry[index - XPP_MENU_ENTRIES];
            if (is_item(e) && item(e)->draw_label) {
                const char *shown = item(e)->draw_label(item(e), index - XPP_MENU_ENTRIES - value_base[e], &dim);
                if (shown) text = shown;
            }
        }
#endif
    }
    else if ((text = declared_text(word)) != 0) {
        icon = 0;
        prefix_icon = declared_text_icon(word);
        for (c = text; *c; ++c) lines |= *c == '\n';
    }
#ifdef XPP_MENU_DRAW_LABEL
    if (text && lines == 0 && xpp_menu_declared_text && declared_text(word) == text) text = xpp_menu_declared_text(text, &dim);
#endif
    if (text) {
        if (*type != MESSAGE_OBJECT && *type != ICON_OBJECT) return 0;
#ifdef FM_XT20_STOCK_MENU
        if (!prefix_icon) prefix_icon = assignment_caption_icon(object, word);
#endif
        if (icon)
            for (c = text; *c; ++c) lines |= *c == '\n';
        args[0] = (unsigned int)FM_Menu_drawCustomText(object, args[-1], word, text, icon, lines, dim, prefix_icon);
        return 1;
    }
#ifdef XPP_MENU_IQ_PAGES
    /* The footer hint of a list is the BACK key icon (art, 0x23b3900) and the text resource 919 EXIT
     * (0x23b38f0, a type 9 text object). BACK on an I.Q. page goes up one level (page_back), so
     * that page draws the plain text resource 447 BACK instead (same record class and size). The
     * object's resource is put back after the draw. The I.Q. list itself keeps EXIT. */
    if (args[-1] == XPP_FOOTER_TEXT_CALLER && *type == XPP_FOOTER_TEXT_TYPE && word == XPP_FOOTER_EXIT_TEXT && ready &&
        xpp_menu_context_open(ui_mode, menu_open) && engine_page_open()) {
        args[0] = (unsigned int)draw_stock_resource(object, XPP_FOOTER_BACK_TEXT, args[-1]);
        return 1;
    }
#endif
    /* A menu theme (menu-theme/xpp, weak) may draw the object restyled: it changes the object only
     * around its own stock draws (xpp_menu_draw_object) and puts every field back. */
    if (xpp_menu_theme_draw) {
        int drawn;
        if (xpp_menu_theme_draw(object, args[-1], &drawn)) {
            args[0] = (unsigned int)drawn;
            return 1;
        }
    }
    return 0;
}

/* The stock osd_line_object_draw, past this hook (for menu-theme/xpp's restyled draws). */
int xpp_menu_draw_object(unsigned int object)
{
    return FM_ENTRY_ARGS_STOCK(osd_line_object_draw_hook, osd_line_object_draw_fn)(object);
}
#endif

/* Settings identity (xpp_menu_settings.h): an item's id is 0x7000 + its items[] index. */
enum { SETTING_FIRST = 0x7000 };

static int item_entry(const struct xpp_menu_item *wanted)
{
    unsigned int i;
    if (!ready || !wanted) return -1;
    for (i = 0; i < item_entries; ++i)
        if (items[i] == wanted) return (int)(xpp_entries + i);
    return -1;
}

int x70_menu_refresh_choices(const struct xpp_menu_item *wanted)
{
    int e = item_entry(wanted);
    if (e < 0) return -2;
    if (!menu_mode()) return -1;
    return refresh_catalog((unsigned int)e);
}

unsigned int x70_menu_item_setting(const struct xpp_menu_item *wanted)
{
    int e = item_entry(wanted);
    return e < 0 ? 0 : SETTING_FIRST + (unsigned int)e - xpp_entries;
}

const struct xpp_menu_item *xpp_menu_item_of_setting(unsigned int id)
{
    if (!ready || id < SETTING_FIRST || id - SETTING_FIRST >= item_entries) return 0;
    return items[id - SETTING_FIRST];
}

unsigned int xpp_menu_item_current(const struct xpp_menu_item *wanted)
{
    int e = item_entry(wanted);
    return e < 0 || action_row(wanted) ? 0 : get_of((unsigned int)e);
}

int xpp_menu_item_staged(const struct xpp_menu_item *wanted, unsigned int *index)
{
    int e = item_entry(wanted);
    if (e < 0 || action_row(wanted) || open_entry() != e) return 0;
    if (index) *index = get_of((unsigned int)e);
    return 1;
}

void xpp_menu_item_apply(const struct xpp_menu_item *wanted, unsigned int index)
{
    int e = item_entry(wanted);
    if (e < 0 || action_row(wanted) || !menu_mode()) return;
    set_of((unsigned int)e, index);
}

#ifdef XPP_MENU_ROW_GREY
/* xpp_menu_entries.h: an item's row key in its list (menucom_request's value for property 6),
 * 0 before the tables are built or for an item not on the card; and whether any mod's gray
 * rule shows a row disabled (the rules alone, not stock's query). */
unsigned int xpp_menu_item_row_key(const struct xpp_menu_item *wanted)
{
    int e = item_entry(wanted);
    return e < 0 ? 0 : entry_item((unsigned int)e);
}

#ifdef XPP_MENU_LAYOUT
/* xpp_menu_item_of_row_key() exists only with the card menu layout. */
int xpp_menu_item_row_has_activate(unsigned int key)
{
    const struct xpp_menu_item *owned;
    if (!ready) return 0;
    owned = xpp_menu_item_of_row_key(key);
    return owned && row_activates(owned);
}
#endif

/* xpp_menu_entries.h: whether a mod entry owns the Fn button of property in REC, as
 * fn_button_press_hook decides. Stock acts on some FUNCx values before it calls
 * fn_button_press, so a dispatch that reads the value asks this first. */
int xpp_menu_fn_press_owned(unsigned int property)
{
    if (ui_mode != MODE_REC) return 0;
    prepare();
    return func_owner(property) >= 0;
}

int xpp_menu_row_greyed(unsigned int property, unsigned int value)
{
    return row_grey(property, value);
}
#endif

/* xpp_menu_entries.h: an XPP_MENU_ENTRY's row key in its list (the engine's
 * ENTRY_ITEM + e), or 0 before the tables are built or for an entry this card
 * does not declare. Menu routes name entries by it. */
unsigned int xpp_menu_entry_row_key(const struct xpp_menu_entry *wanted)
{
    unsigned int e;
    if (!ready || !wanted) return 0;
    for (e = 0; e < xpp_entries; ++e)
        if (entry(e) == wanted) return entry_item(e);
    return 0;
}

/* The row key FUNCTION (Fn) SETTING's button list shows for the button whose FUNCx property is
 * property: the entry's key while an entry owns the button, else 0 (no entry key is 0: the stock
 * FUNCx value is read and converted as stock does). The X-T3 (xp4/function_list.c) and the X-T2
 * (xpp/xt2-441/function_list.c) draw that list's icons from their own setp_get call. */
unsigned int xpp_menu_fn_list_key(unsigned int property)
{
    int e;
    if (!ready || !menu_mode()) return 0;
    e = func_owner(property);
    return e < 0 ? 0 : entry_key((unsigned int)e);
}

#ifdef XP4_TARGET
/* Whether an entry owns the Fn button being pressed in REC, as fn_button_press_hook decides: the
 * X-Processor 4's Fn dispatch (xp4/function_dispatch.c) then takes IMAGE SIZE's case, which
 * calls fn_open_chooser. */
int xpp_menu_fn_dispatch_owned(void)
{
    if (ui_mode != MODE_REC) return 0;
    prepare();
    return fn_entry() >= 0;
}
#endif

#ifdef XPP_STOCK_SECTION_RAW_CONVERSION_PAGE_ROWS
extern const char raw_menu_draw_label_call[], raw_menu_draw_choice_call[];
extern void raw_menu_draw_text(void *object);

/* The converter's legacy UILIB path tests for a stock message ID before
 * reaching the glyph renderer. Borrow SHARPNESS's label and choice metrics
 * when resolving the stock resources. UILIB retains the line pointer until it
 * consumes the draw, so each visible label needs a stable buffer. */
enum { RAW_GLYPH_SLOTS = 16 };
struct raw_glyph_slot { unsigned int resource; unsigned short line[XPP_MENU_LABEL]; };
static struct raw_glyph_slot raw_glyph_slots[RAW_GLYPH_SLOTS];
static unsigned int raw_glyph_next;
static const unsigned short *raw_glyph_line;
static unsigned int raw_glyph_resource;

static void FM_Menu_drawRawText(void *object)
{
    unsigned int *resource = (unsigned int *)object + 1;
    unsigned int word = *resource;
    const char *label = ui_mode == MODE_PLAY && (word & ~0xfffu) == RAW_TEXT_TAG ?
        xpp_menu_word_text(TAG | (word & 0xfffu)) : 0;
    if (!label) {
        raw_menu_draw_text(object);
        return;
    }

    unsigned int slot, n;
    for (slot = 0; slot < RAW_GLYPH_SLOTS; ++slot)
        if (raw_glyph_slots[slot].resource == word) break;
    if (slot == RAW_GLYPH_SLOTS) {
        slot = raw_glyph_next;
        raw_glyph_next = (raw_glyph_next + 1) % RAW_GLYPH_SLOTS;
        raw_glyph_slots[slot].resource = word;
    }
    unsigned short *line = raw_glyph_slots[slot].line;
    for (n = 0; n < XPP_MENU_LABEL - 1 && label[n]; ++n)
        line[n] = 0xe100u + (unsigned char)label[n];
    line[n] = 0;

    const unsigned short *previous_line = raw_glyph_line;
    unsigned int previous_resource = raw_glyph_resource;
    raw_glyph_line = line;
    raw_glyph_resource = (word & 0xfffu) < XPP_MENU_ENTRIES ? 0x12eu : 0x671u;
    *resource = raw_glyph_resource;
    raw_menu_draw_text(object);
    *resource = word;
    raw_glyph_line = previous_line;
    raw_glyph_resource = previous_resource;
}
FM_HOOK_BL(raw_menu_draw_label_call, FM_Menu_drawRawText);
FM_HOOK_BL(raw_menu_draw_choice_call, FM_Menu_drawRawText);

int FM_Menu_rawResourceData(unsigned int *args)
{
    if (!raw_glyph_line || args[0] != raw_glyph_resource || args[1] != 0)
        return 0;
    args[0] = (unsigned int)raw_glyph_line;
    return 1;
}
FM_HOOK_ENTRY_ARGS(resource_data, FM_Menu_rawResourceData);
#endif

/* The text a resource word names, or 0: a label word (TAG | index) or the XPP_MENU_TEXT_WORD of a
 * declaration. An entry's title label follows its label_text callback while a menu is open.
 * Both target text adapters and XPP menu-model readers use this resolver. */
const char *xpp_menu_word_text(unsigned int word)
{
    unsigned int index = word & 0xfff;
    if (refused) return 0;
    if ((word & ~0xfffu) == TAG) {   /* the whole high part, so a declaration's address never reads as a label */
        if (!ready || index >= ALL_LABELS) return 0;
        if (menu_mode() && index < XPP_MENU_ENTRIES) {
            unsigned int e = index;
            if (e < entries && is_item(e) && item(e)->label_text) return item(e)->label_text(item(e));
        }
        return labels[index];
    }
    return declared_text(word);
}

unsigned int xpp_menu_effective_key(unsigned int property)
{
    extern char setp_effective_get[];
    typedef unsigned int effective_key_fn(unsigned int);
    unsigned int key;
    if (menu_mode() && xpp_menu_stock_effective_key && xpp_menu_stock_effective_key(property, &key))
        return key;
    return ((effective_key_fn *)setp_effective_get)(property);
}

unsigned int xpp_menu_availability_key(unsigned int property, unsigned int key)
{
    if (menu_mode() && xpp_menu_stock_like) xpp_menu_stock_like(property, &key);
    return key;
}

#ifdef XPP_MENU_CONNECTION
/* Stock's MENU/OK and RIGHT actions open a row of CONNECTION SETTING by its key: the list has a property of its own,
 * and the actions compare the row under the cursor with each stock key. A key they do not know leaves the list
 * (MENU/OK) or does nothing (RIGHT). A mod's row answers with CONNECTION MODE's key, whose case opens the row's value
 * popup and nothing else, so stock opens the mod's popup the same way. */
extern unsigned int ui_menu_get_current_entry_value(void);
extern const char menu_connection_right_row_key_call[], menu_connection_ok_row_key_call[];

unsigned int FM_Menu_connectionRowKey(void)
{
    return cursor_item() ? XPP_STOCK_SECTION_CONNECTION_KEY_MODE : ui_menu_get_current_entry_value();
}
FM_HOOK_BL(menu_connection_right_row_key_call, FM_Menu_connectionRowKey);
FM_HOOK_BL(menu_connection_ok_row_key_call, FM_Menu_connectionRowKey);
#endif

FM_HOOK_ENTRY_ARGS(fn_button_press, fn_button_press_hook);
FM_HOOK_ENTRY_ARGS(fn_open_chooser, fn_open_chooser_hook);
FM_HOOK_ENTRY_ARGS(menu_table_by_key, menu_table_by_key_hook);
FM_HOOK_ENTRY_ARGS(menucom_request, menucom_request_hook);
FM_HOOK_ENTRY_ARGS(setp_check_dependencies, setp_check_dependencies_hook);
FM_HOOK_ENTRY_ARGS(setp_apply_row, setp_apply_row_hook);
FM_HOOK_ENTRY_ARGS(setp_effective_get, setp_effective_get_hook);
FM_HOOK_ENTRY_ARGS(menu_shown_value, menu_shown_value_hook);
FM_HOOK_ENTRY_ARGS(bank_snapshot, bank_snapshot_hook);

#ifdef FM_XT20_STOCK_MENU
/* Apply a stock row and any installed stock choice projection. The caller
 * owns rollback and commit, so apply observers do not see this as a choice
 * made by hand. */
void FM_xppMenuPreviewStockRow(unsigned int property, unsigned int key)
{
    unsigned int args[2] = {property, key};
    if (xpp_menu_stock_preview && xpp_menu_stock_preview(args)) return;
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, void (unsigned int, unsigned int))(args[0], args[1]);
}
#endif

/* Settings changed while a menu is open (a recipe apply that finishes after the chooser closed)
 * are not in stock's checkpoint, so the next DISP/BACK restore would undo them. This takes a
 * checkpoint now through the stock symbol, so the hook above runs as for any other op 0.
 * restore_pending is cleared first: a chooser or popup still shown must not have its value
 * committed again (commit would re-apply the recipe). Outside the menu modes nothing is done. */
void x70_menu_refresh_checkpoint(void)
{
    if (!menu_mode()) return;
    restore_pending = 0;
    closed_entry = -1;
    ((void (*)(unsigned int))bank_snapshot)(0);
}
#ifdef XP4_TARGET
/* A mod-owned row for pages other than the stock menu (xpp_menu_property.h). */
static int valued_entry(unsigned int property)
{
    int e;
    prepare();
    e = entry_by_property(property);
    if (e < 0) return -1;
    if (is_item((unsigned int)e)) {
        const struct xpp_menu_item *owned = item((unsigned int)e);
        if (owned->page || !item_visible(owned)) return -1;
        /* A page opens no chooser of the engine's, where a catalog's count would be sampled again (the count
         * taken with the tables misses what a mod adds at startup, a button trigger it registers for one), so
         * the count is asked here. An empty or refused answer keeps the last one. */
        if (owned->dynamic_choices) {
            unsigned int count = choices_count(owned);
            if (count) item_counts[(unsigned int)e - xpp_entries] = count;
        }
    }
    return count_of((unsigned int)e) ? e : -1;
}

static int plain_entry(unsigned int property)
{
    int e = valued_entry(property);
    return e >= 0 && is_item((unsigned int)e) && row_activates(item((unsigned int)e)) ? -1 : e;
}

unsigned int xpp_menu_property_values(unsigned int property)
{
    int e = plain_entry(property);
    return e < 0 ? 0 : count_of((unsigned int)e);
}

const char *xpp_menu_property_label(unsigned int property, unsigned int index)
{
    int e = valued_entry(property);
    const struct xpp_menu_item *owned;
    if (e < 0 || index >= count_of((unsigned int)e)) return 0;
    owned = is_item((unsigned int)e) ? item((unsigned int)e) : 0;
    /* An item's value tables are built when its popup is first shown, so its labels are read from
     * the declaration; an entry's are built with the tables. */
    if (owned && owned->dynamic_choices && owned->dynamic_choices->label)
        return owned->dynamic_choices->label(owned, index);
    if (owned && owned->choice_labels) return owned->choice_labels[index];
    return labels[value_label((unsigned int)e, index)];
}

int xpp_menu_property_allowed(unsigned int property, unsigned int index)
{
    int e = plain_entry(property);
    const struct xpp_menu_item *owned;
    if (e < 0 || index >= count_of((unsigned int)e)) return 0;
    owned = is_item((unsigned int)e) ? item((unsigned int)e) : 0;
    return !owned || !owned->dynamic_choices || !owned->dynamic_choices->allowed ||
        owned->dynamic_choices->allowed(owned, index);
}

/* The row that opens a page its siblings share (.open_page), by the caption property caption_child
 * gave its row (the row's entry property); 0 for any other property. */
static const struct xpp_menu_item *page_alias(unsigned int property)
{
    const int e = entry_by_property(property);
    const struct xpp_menu_item *owned = e >= 0 && is_item((unsigned int)e) ? item((unsigned int)e) : 0;
    return owned && owned->open_page && owned->value_resource_fn && item_visible(owned) ? owned : 0;
}

const struct menu_table *xpp_menu_property_shared_page(unsigned int property)
{
    const struct xpp_menu_item *alias;
    prepare();
    if (refused) return 0;
    alias = page_alias(property);
    return alias ? &xpp_menu_pages[page_index(alias->open_page)] : 0;
}

int xpp_menu_property_current(unsigned int property)
{
    int e = plain_entry(property);
    const struct xpp_menu_item *owned;
    if (e < 0) return -1;
    owned = is_item((unsigned int)e) ? item((unsigned int)e) : 0;
    if (owned && owned->dynamic_choices) {
        const int current = owned->dynamic_choices->current ? owned->dynamic_choices->current(owned) : -1;
        return current >= 0 && (unsigned int)current < count_of((unsigned int)e) ? current : -1;
    }
    return (int)get_of((unsigned int)e);
}

const struct menu_table *xpp_menu_property_page(unsigned int property)
{
    const struct xpp_menu_item *alias;
    unsigned int p = property - PAGE_ID;
    prepare();
    if (refused) return 0;
    alias = page_alias(property);
    if (alias) {
        /* The page is read through its opener's row: that row becomes the shared page's context
         * and the page's rows are evaluated in it, as stock's own push of the page does. */
        p = (unsigned int)page_index(alias->open_page);
        if (alias != focal_page_opener) {
            focal_page_opener = alias;
            refresh_alias_page(alias, xpp_menu_pages[p].parent, 0, 0);
        }
        return &xpp_menu_pages[p];
    }
    if (property < PAGE_ID || p >= page_count || !page_caption_slots[p]) return 0;
    return &xpp_menu_pages[p];
}

const struct menu_table *xpp_menu_hidden_setting(unsigned int property)
{
#ifdef XPP_MENU_ROW_HIDE
    unsigned int l, n;
    prepare();
    if (refused) return 0;
    for (l = 1; l <= ENGINE_LISTS; ++l) {
        const struct xpp_menu_stock_list *list = list_of(l);
        if (!list) continue;
        for (n = 0; n < list->stock_rows; ++n) {
            const struct menu_table *setting = (const struct menu_table *)list->stock_row_source[n].child;
            if (setting && setting->property == property &&
                rule_hides(LIST_PROPERTY, list->stock_row_source[n].key)) return setting;
        }
    }
#else
    (void)property;
#endif
    return 0;
}

/* A caption as a text word: a mod text resource named by its address (X70_RESOURCE_ID) is the
 * declared text word of that resource; any other word is already one. */
static unsigned int caption_word(unsigned int resource)
{
    const struct x70_text_resource *text = (const struct x70_text_resource *)resource;
    return !(resource & 3) && in_mod_regions(resource, sizeof *text) &&
        text->magic == X70_TEXT_RESOURCE_MAGIC ? resource + XPP_DECLARED_TEXT_BIAS : resource;
}

unsigned int xpp_menu_property_caption(unsigned int property)
{
    const struct xpp_menu_item *alias, *owned;
    int e;
    prepare();
    if (refused) return 0;
    alias = page_alias(property);
    if (alias) return caption_word(page_value_resource(alias));
    if (xpp_menu_property_page(property)) return caption_word(page_value_resource(pages[property - PAGE_ID]));
    e = plain_entry(property);
    owned = e >= 0 && is_item((unsigned int)e) ? item((unsigned int)e) : 0;
    if (!owned || !owned->value_resource_fn || (owned->dynamic_choices && owned->dynamic_choices->current &&
        owned->dynamic_choices->current(owned) >= 0)) return 0;
    return caption_word(owned->value_resource_fn(owned));
}

int xpp_menu_property_page_index(const struct menu_table *table)
{
    int p;
    prepare();
    if (refused) return -1;
    p = table_index((unsigned int)table, xpp_menu_pages, page_count);
    return p >= 0 && page_rows_of[p] ? p : -1;
}

const struct menu_table *xpp_menu_property_page_at(unsigned int index)
{
    prepare();
    return refused || index >= page_count || !page_rows_of[index] ? 0 : &xpp_menu_pages[index];
}

int xpp_menu_property_heading(unsigned int key)
{
    const struct xpp_menu_item *owned;
    prepare();
    owned = refused ? 0 : xpp_menu_item_of_row_key(key);
    return owned && owned->heading;
}

int xpp_menu_property_activates(unsigned int key)
{
    const struct xpp_menu_item *owned;
    prepare();
    owned = refused ? 0 : xpp_menu_item_of_row_key(key);
    return owned && owned->activate;
}

#ifndef XPP_MENU_IQ_PAGES
/* Page tables without IQ pages: every page's rows again, as opening one in stock's menu builds
 * them (the IQ pages' definition is build_pages' above). */
int xpp_menu_pages_refresh(void)
{
    unsigned int p;
    if (!ready || refused || menu_open) return -1;
#ifdef XPP_MENU_LABEL_TEXT
    for (p = xpp_entries; p < entries; ++p)
        if (item(p)->parent_item && item(p)->label_text) copy_title(p, item(p)->label_text(item(p)));
#endif
    for (p = 0; p < page_count; ++p) refresh_page(p);
    return 0;
}
#endif

int xpp_menu_property_choose(unsigned int property, unsigned int index)
{
    int e = plain_entry(property);
    if (e < 0 || !xpp_menu_property_allowed(property, index)) return 0;
    set_of((unsigned int)e, index);
    commit_value((unsigned int)e);
    save_value((unsigned int)e);
    return 1;
}
#endif

#ifndef XP4_TARGET
FM_HOOK_ENTRY_ARGS_CHAIN(osd_line_object_draw, osd_line_object_draw_hook,
                     FM_STOCK_WORD(osd_line_object_draw), FM_StockDisplay_draw);
#endif
FM_HOOK_ENTRY_ARGS(setp_get_body, setp_get_hook);
FM_HOOK_ENTRY_ARGS(conv_lookup_body, conv_lookup_hook);
