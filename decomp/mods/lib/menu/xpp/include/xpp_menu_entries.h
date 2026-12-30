/* Mod settings in the X-T20's native menus. Contract and limits: decomp/mods/lib/menu/xpp/README.md.
 *
 * A mod declares each setting with XPP_MENU_ENTRY; the library, linked once
 * per card, gives every declared entry
 *   - a row in FUNCTION (Fn) SETTING's value list: a button assigned to it
 *     opens the entry's chooser (the vertical strip of an Fn button set to
 *     IMAGE SIZE), with the stock staged preview (every cursor move calls
 *     set, MENU/OK keeps it, DISP/BACK restores the value from the open);
 *   - a row in EDIT/SAVE QUICK MENU's value list: the Q screen's slot then
 *     shows the entry's title and current value as text;
 *   - with `setup_list`, a row in that SET-UP list (at its end, or after the
 *     stock row `setup_after_key` names): the row shows the entry's title and
 *     current value, and RIGHT or MENU/OK opens the entry's values with the
 *     same staged preview.
 * Fn assignments are stored once by the XPP menu library in
 * `controls.function`. A direct action may set `fn_action_identity` to its
 * stable action ID; chooser values remain RAM only unless their feature
 * implementation persists them.
 *
 * Entries are ordered by name (the section suffix), so the order does not
 * depend on link order. */
#ifndef XPP_MENU_ENTRIES_H
#define XPP_MENU_ENTRIES_H
#ifndef XPP_MENU_HEADER_H
#include "xpp_menu_header.h"   /* XPP_DECLARED_TEXT_BIAS, XPP_MENU_BOUND_*: generated for the target by
                                * lib/menu/xpp-layout, or supplied by a target header */
#endif

#ifndef XPP_MENU_ENTRIES_MAX    /* a target header may raise it (x100f-212: 16) */
#define XPP_MENU_ENTRIES_MAX 8
#endif
#ifndef XPP_MENU_PAGES_MAX      /* a target header may raise it (x100f-212 with XPP_MENU_IQ_PAGES: 8) */
#define XPP_MENU_PAGES_MAX 4
#endif
#ifndef XPP_MENU_PAGE_LAYOUTS_MAX /* page layouts the card's layouts may name (x100f-212: the X70 tree, 16); a
                                   * layout whose page is not on the card takes no page slot */
#define XPP_MENU_PAGE_LAYOUTS_MAX XPP_MENU_PAGES_MAX
#endif
enum {
#ifdef XPP_MENU_BOUND_ENTRIES
    XPP_MENU_ENTRIES = XPP_MENU_BOUND_ENTRIES,  /* combined entry and item declarations per card */
    XPP_MENU_VALUES = XPP_MENU_BOUND_VALUES,    /* values per entry */
#endif
    XPP_MENU_PAGES = XPP_MENU_PAGES_MAX,       /* item pages per card */
    XPP_MENU_PAGE_LAYOUTS = XPP_MENU_PAGE_LAYOUTS_MAX,
    XPP_MENU_LABEL = 32,    /* label bytes, with the terminating zero */
};

/* Stock item lists an entry can ask for a row in (`setup_list`), and that an item's
 * parent names (struct xpp_menu_list). */
enum {
    XPP_MENU_SETUP_SAVE_DATA = 1,   /* SET UP > SAVE DATA SET-UP (SETUP_SAVE_TBL) */
    XPP_MENU_SETUP_IMAGE = 2,       /* the REC menu's I.Q. page (RECMENU_IMAGE_TBL): lib/menu-shooting */
    XPP_MENU_SETUP_ROOT = 3,        /* the SET-UP tab's section list (SETUP_TBL): lib/menu-setup */
    XPP_MENU_SETUP_BUTTONS = 4,     /* BUTTON/DIAL SETTING: lib/menu-buttons */
    XPP_MENU_SETUP_MOVIE = 5,       /* REC movie tab (MOVIE SET-UP on X70): lib/menu-movie */
    XPP_MENU_SETUP_LISTS = 5,
    XPP_MENU_SETUP_SCREEN = XPP_MENU_SETUP_LISTS + 1,   /* SET UP > SCREEN SET-UP (setup_show_table) */
    XPP_MENU_SETUP_AFMF = XPP_MENU_SETUP_LISTS + 2, /* REC AF/MF tab */
};
#if defined(XPP_MENU_BKT) && !defined(XPP_MENU_LAYOUT)
/* The BKT SETTING page's rows on a body without the card layout (target-header switch
 * XPP_MENU_BKT; README "The BKT SETTING page"). The layout enum below numbers the list
 * itself where XPP_MENU_LAYOUT is on. */
enum { XPP_MENU_SETUP_BKT = XPP_MENU_SETUP_LISTS + 1 };
#endif
#ifndef XPP_MENU_LAYOUT
/* The REC menu's SHOOTING SETTING list on a body without the card layout (target-header switch
 * XPP_MENU_SHOOTING with the target's menu_layout.section_lists.shooting; README "The SHOOTING
 * SETTING list"). The layout enum below gives the list the same number where XPP_MENU_LAYOUT is on.
 * The number is always named: a mod built without the target header places its rows by it. */
enum { XPP_MENU_SETUP_SHOOTING = XPP_MENU_SETUP_AFMF + 2 };
#endif
#if defined(XPP_MENU_SHOOTING) && !defined(XPP_MENU_LAYOUT)
extern struct xpp_menu_list xpp_menu_shooting_node;
#endif
#if defined(XPP_MENU_CONNECTION) && !defined(XPP_MENU_LAYOUT)
/* SET UP > CONNECTION SETTING (target-header switch XPP_MENU_CONNECTION, with XPP_MENU_SHOOTING and the target's
 * menu_layout.section_lists.connection; README "The CONNECTION SETTING list"). */
enum { XPP_MENU_SETUP_CONNECTION = XPP_MENU_SETUP_SHOOTING + 1 };
#endif
#if defined(XPP_MENU_MOVIE_POSITION) && !defined(XPP_MENU_LAYOUT)
/* The MOVIE SETTING list of the menu stock opens at the mode dial's movie position (target-header switch
 * XPP_MENU_MOVIE_POSITION, with XPP_MENU_CONNECTION and the target's menu_layout.section_lists.movie_position; README
 * "The movie position's MOVIE SETTING list"). No declaration names it: it repeats the rows of XPP_MENU_SETUP_MOVIE. */
enum { XPP_MENU_SETUP_MOVIE_POSITION = XPP_MENU_SETUP_CONNECTION + 1 };
#endif
#if defined(XPP_REC_PAGE_INDEX) && !defined(XPP_MENU_LAYOUT)
/* Whether stock shows the list in its shooting or movie menu. A page of the mods below such a list needs a screen
 * number of that menu (XPP_REC_PAGE_INDEX): with SAVE DATA SETTING's number, DISP/BACK or a half-press on the page
 * leaves the camera between menu and shooting (X-S10 3.11, 2026-12-26). */
static inline int xpp_menu_rec_list(unsigned int list)
{
    switch (list) {
    case XPP_MENU_SETUP_IMAGE:
    case XPP_MENU_SETUP_MOVIE:
    case XPP_MENU_SETUP_AFMF:
#ifdef XPP_MENU_BKT
    case XPP_MENU_SETUP_BKT:
#endif
#ifdef XPP_MENU_SHOOTING
    case XPP_MENU_SETUP_SHOOTING:
#endif
#ifdef XPP_MENU_MOVIE_POSITION
    case XPP_MENU_SETUP_MOVIE_POSITION:
#endif
        return 1;
    default:
        return 0;
    }
}
#endif
#ifdef XPP_STOCK_SECTION_CONNECTION_KEY_MODE
/* The list as an item's parent, and the .setup_after_key of a row after its CONNECTION MODE. */
extern struct xpp_menu_list xpp_menu_connection_node;
#define XPP_MENU_AFTER_CONNECTION_MODE ((unsigned int)XPP_STOCK_SECTION_CONNECTION_KEY_MODE + 1u)
#endif

struct xpp_menu_item;
#if defined(XPP_MENU_AFMF) || defined(FM_XT20_STOCK_MENU)
extern struct xpp_menu_list xpp_menu_afmf_node;
#endif
/* SCREEN SET-UP as an item parent: the X-T20's stock-section lists, or a target that declares the list
 * (XPP_SCREEN_ROWS and the rest, README "SCREEN SET-UP"; menu_entries.c). */
#if defined(XPP_SCREEN_ROWS) || defined(FM_XT20_STOCK_MENU)
extern struct xpp_menu_list xpp_menu_screen_node;
#endif

struct xpp_menu_entry {
    const char *title;                  /* ASCII, at most XPP_MENU_LABEL - 1 characters */
    unsigned int count;                 /* values 0 .. count - 1, at most XPP_MENU_VALUES */
    const char *const *values;          /* value labels, or 0 to use format */
    void (*format)(unsigned int value, char *text);   /* writes value's label (XPP_MENU_LABEL bytes) */
    unsigned int (*get)(void);          /* the current value */
    void (*set)(unsigned int value);    /* apply value (< count); called on every chooser cursor move */
    unsigned int setup_list;            /* 0, or an XPP_MENU_SETUP_* list */
    const unsigned int *quick_icons;    /* count icon IDs the Q tile draws for the values, or 0
                                         * for the value text (mod icons: lib/xpp-icons) */
    unsigned int fn_icon;               /* the setting's icon ID in the Fn value list and the Fn
                                         * button list, or 0 for the IMAGE SIZE row's */
    unsigned int quick_list_icon;       /* its icon ID in EDIT/SAVE QUICK MENU's value list, or 0
                                         * for the IMAGE SIZE row's */
    unsigned int setup_after_key;       /* XPP_MENU_SETUP_AFTER_KEY(key): the setup_list row follows
                                         * the stock row with that key; 0, or a key the list lacks,
                                         * puts it at the end of the list */
    unsigned int capacity;              /* value-pool slots kept for xpp_menu_entry_recount (0: count),
                                         * at most XPP_MENU_VALUES */
    const void *hidden_by_provider;      /* weak object address: when linked, omit this entry's
                                         * Fn/Q/list/page rows; keep its index and value storage */
    unsigned int assignment_exclusions; /* XPP_MENU_EXCLUDE_FN and XPP_MENU_EXCLUDE_Q */
    unsigned int quick_summary_icon;   /* optional glyph beside the value on a text-valued Q tile */
    const char *(*quick_value_text)(unsigned int value); /* optional live caption */
    /* Both callbacks are needed when the choice index alone cannot restore
     * the exact state at the stock menu checkpoint. */
    void (*checkpoint)(void);
    void (*restore)(void);
    int (*hidden)(void);                /* current mode excludes this setting and its choices */
    const char *identity;               /* stable declaration name used by target-owned menu registrations */
    unsigned int custom_save_after_key; /* XPP_MENU_SETUP_AFTER_KEY(key): also a row of EDIT/SAVE CUSTOM
                                         * SETTING's slot page (lib/menu's XP4 provider), after the stock row
                                         * with that key; 0: no row there */
    /* A row of that item page (X70_MENU_ITEM with .page) instead of a setup_list row: the page's rows
     * order by key, as its items' .key (an entry before an item or page with the same key). Needs no
     * setup_list and no setup_after_key; the Fn, Q and EDIT/SAVE CUSTOM SETTING rows stay. */
    const struct xpp_menu_item *parent_item;
    int key;
    unsigned int feature;               /* set by XPP_MENU_ENTRY: while HIDE FEATURES hides this feature
                                         * (lib/features) the entry is hidden as by .hidden; 0: none */
    /* 0: the value popup is its list's (the X-Pro3's I.Q. list: kind 0, a list over the menu). XPP_MENU_POPUP_DRUM:
     * stock's drum over live view, as COLOR CHROME EFFECT's (table header kind 3; title in the value records' word 0,
     * the drum column's labels in word 4), so a change is seen on the image while it is chosen. The drum's top is value
     * 0 and DOWN steps to the next value (stock: STRONG, WEAK, OFF), so list + before - for UP to raise a value.
     * X-Pro3 2.00 (emulator and camera, 2026-12-15). */
    unsigned int popup_kind;
};
enum { XPP_MENU_POPUP_DRUM = 3u };

#ifdef FM_XT20_STOCK_MENU
/* A row the engine publishes in a stock list or a page. The X-T20 MY MENU adapter
 * uses these records to extend a native menu without reimplementing row visibility,
 * declaration identity or the engine's table selection. `child` is the table the
 * home menu uses; `key` is the row key and `label_word` is its tagged text resource. */
struct xpp_menu_registered_row {
    const char *identity;
    unsigned int home_list;
    unsigned int key;
    unsigned int label_word;
    const struct menu_table *child;
    unsigned int page;
};
/* A declared option with values, by its identity: an XPP_MENU_ENTRY's name or an X70_MENU_ITEM's.
 * Another control can offer the option's choices without a menu open. Labels and counts are live,
 * so an index is good only until the option's catalog changes. Call on the UI task. */
struct xpp_menu_option { const struct xpp_menu_entry *entry; const struct xpp_menu_item *item; };
/* 0: no mod in this build declares it. A declaration never moves, so a caller may keep the answer; whether it is
 * shown can change and is asked each time. */
int xpp_menu_option_declared(const char *identity, struct xpp_menu_option *option);
int xpp_menu_option_visible(const struct xpp_menu_option *option);
unsigned int xpp_menu_option_count(const struct xpp_menu_option *option);
int xpp_menu_option_current(const struct xpp_menu_option *option);                /* -1: none of them */
void xpp_menu_option_label(const struct xpp_menu_option *option, unsigned int index, char *out, unsigned int capacity);
void xpp_menu_option_set(const struct xpp_menu_option *option, unsigned int index);
/* Copy the prepared registry in one pass. Returns the row count, or -1 if
 * `capacity` cannot hold every visible row. */
int xpp_menu_registered_rows(struct xpp_menu_registered_row *rows, unsigned int capacity);
/* The resource the home list draws the registered row `key` with (its row template and label), or 0
 * when the list is not an engine list or does not hold the row. */
const struct menu_resource *xpp_menu_registered_row_resource(unsigned int home_list, unsigned int key);
#endif

/* Optional target policy for one native Q choice. The replacement keeps the
 * native assignment key, including existing layouts. retired_key/item mirror
 * the native empty choice while leaving the stored layout bytes intact. */
struct xpp_menu_quick_replacement {
    const struct xpp_menu_entry *entry;
    unsigned int choice_key, item_key, retired_key, retired_item, empty_key, empty_item;
    /* Every dial position displays the same live summary, independent of its key. */
    unsigned char live_summary;
    /* The entry (its identity) a slot still holding retired_key shows instead of
     * the empty choice, when it is linked and Q-assignable: the stored layout is
     * kept, and choosing anything in the Q editor replaces it as usual. */
    const char *retired_default;
};

int xpp_menu_quick_selected(const struct xpp_menu_entry *entry);

/* Places an entry's list row after a stock row; entries sharing an anchor keep their name order. */
#define XPP_MENU_SETUP_AFTER_KEY(key) ((unsigned int)(key) + 1u)

/* Host checks build these declarations as Mach-O objects on macOS. */
#if defined(__APPLE__)
#define XPP_MENU_ENTRY_SECTION_(name) "__DATA,__xpp_entries"
#define XPP_MENU_ROW_SECTION_(name) "__DATA,__xpp_rows"
#else
#define XPP_MENU_ENTRY_SECTION_(name) ".xpp.menu_entries." #name
#define XPP_MENU_ROW_SECTION_(name) ".xpp.menu_rows." #name
#endif
/* The declaring mod's feature, 0 for none. */
#ifdef FM_FEATURE_KEY
#define XPP_MENU_FEATURE FM_FEATURE_KEY
#else
#define XPP_MENU_FEATURE 0u
#endif
#define XPP_MENU_ENTRY(name, ...) XPP_MENU_ENTRY_OF_FEATURE(name, XPP_MENU_FEATURE, __VA_ARGS__)
/* XPP_MENU_ENTRY owned by another feature than its mod's; 0 is always shown. */
#define XPP_MENU_ENTRY_OF_FEATURE(name, feature_key, ...) \
    __attribute__((section(XPP_MENU_ENTRY_SECTION_(name)), used, aligned(4))) \
    const struct xpp_menu_entry name = { __VA_ARGS__, .identity = #name, .feature = (feature_key) }

/* An X70_MENU_ITEM declaration on the X-Processor Pro (lib/menu's X-T20 header
 * defines the macro with this record; shared mod sources only fill it). The engine
 * gives the item the same Fn, Q and list-row treatment as an XPP_MENU_ENTRY whose
 * .setup_list is the item's parent list:
 *   title   = .label
 *   values  = .choice_labels, in .choices order (a zero name ends .choices)
 *   get     = index of the .choices value equal to *.value
 *   set     = store that choice's value in *.value and, when it changed, request
 *             the save of .file through lib/settings (weakly: a card with items
 *             links it), then call .changed with the new value
 * The declaration's .key orders the items among themselves; the items follow the
 * XPP_MENU_ENTRY declarations, in name order as those are.
 *
 * Only the fields below exist on this body. A stock-list .parent names an
 * identity supplied by its binding library; .parent_item names a declared
 * page. Unsupported fields or undefined stock-list identities fail compilation
 * or linking, and page-tree relationships are checked in the linked image. */
/* A stock list an item extends: an identity its binding library defines (list is an
 * XPP_MENU_SETUP_* value); this body's x70_menu.h names it struct x70_menu_node. */
struct xpp_menu_list { unsigned int list; };
struct menu_table;
struct x70_settings_file;     /* lib/settings: the card-backed settings section a save is requested for */
struct xpp_menu_item;
struct menu_table;
/* The declaration's stable settings identity (x70_menu.h). */
struct xpp_menu_setting {
    const struct xpp_menu_item *item;
    const char *name;
    unsigned int feature;      /* the declaring mod's feature key (lib/features), 0 for none */
};
/* A page's rows name its declaration with parent_item. A standalone page is
 * reached through open_page aliases; title_text then sees the current opener
 * and context. On SET-UP lists a page may itself have parent_item: native
 * child tables support up to four declared page levels, checked after linking
 * (cycles and missing page parents also fail the build). BACK/LEFT returns to
 * the parent cursor. Without XPP_MENU_IQ_PAGES or XPP_MENU_IQ_PAGE_TABLES, I.Q. root pages remain flat;
 * a real child page under such a flat root is unsupported. initial_key is
 * not implemented. */
struct xpp_menu_page {
    const char *title;          /* the page title; null: the opening item's label */
    const char *(*title_text)(const struct xpp_menu_item *item);
};
/* lib/menu's struct x70_menu_choices on this body (this body's x70_menu.h names it so):
 * a catalog of count() values, indices 0 .. count - 1. */
struct xpp_menu_choices {
    unsigned int (*count)(const struct xpp_menu_item *item);
    const char *(*label)(const struct xpp_menu_item *item, unsigned int index);
    int (*current)(const struct xpp_menu_item *item);           /* -1: none */
    void (*apply)(const struct xpp_menu_item *item, unsigned int index);
    int (*allowed)(const struct xpp_menu_item *item, unsigned int index); /* optional */
    /* Optional preview transaction for catalogs whose effects span more state
     * than the visible choice index. The engine calls checkpoint when it saves
     * the open value, and restore on DISP/BACK instead of applying the saved
     * index. Supply both or neither. */
    void (*checkpoint)(const struct xpp_menu_item *item);
    void (*restore)(const struct xpp_menu_item *item);
    /* Optional: MENU/OK accepted the value list with index chosen (apply ran on each cursor
     * move before it; DISP/BACK calls restore instead, or applies the saved index). */
    void (*commit)(const struct xpp_menu_item *item, unsigned int index);
    /* Optional: nonzero when MENU/OK on row index keeps the value list open. The engine calls
     * commit for the press, rebuilds the stock list from the rows count() and label() now
     * report, stages the first row for which keep_open is zero and redraws; the popup stays up
     * on the new rows. Only effective on bodies that define xpp_menu_stock_resync; elsewhere
     * stock closes the list after commit. */
    int (*keep_open)(const struct xpp_menu_item *item, unsigned int index);
    /* Optional choice index for live Q display and dial steps; -1 uses current(). */
    int (*quick_current)(const struct xpp_menu_item *item);
    /* Optional, for an item that also has .activate: nonzero while MENU/OK opens the value list,
     * zero while the row acts as one without values does, through .activate. */
    int (*opens)(const struct xpp_menu_item *item);
};
struct xpp_menu_item {
    const struct xpp_menu_list *parent;
    int key;
    const char *label;
    struct x70_settings_file *file;
    volatile int *value;
    /* lib/settings' struct x70_setting_choice[]: {name, value} records, ended by a
     * zero name. The engine does not link lib/settings, so it reads the two words
     * through its own layout copy (menu_entries.c). */
    const void *choices;
    const char *const *choice_labels;
    /* Called with the new value after a choice stored a different value (X70: after
     * the commit's store). This body applies a choice on every chooser cursor move,
     * so it is called once per actual change, beside the save request. */
    void (*changed)(int value);
    /* Accepted for the shared declaration; nothing on this body reads them:
     *   short_label     the X70's compact slots (control ring); the body has none.
     *   q_context_free  every Fn/Q row is context-free here.
     *   q_assignable    every item with values is offered in the Fn and Q value lists here,
     *                   with or without it (as the ported rows were before).
     * (More such fields follow .activate.) */
    const char *short_label;
    unsigned int q_context_free;
    unsigned int q_assignable;
    /* A catalog instead of .choices/.choice_labels/.value: its live count must fit
     * both choice_capacity and XPP_MENU_VALUES. Larger counts are refused, never
     * truncated. Counts and labels are sampled at preparation and refreshed before
     * opening a chooser/page, or through x70_menu_refresh_choices on the UI task.
     * current() is the shown value (-1: the first). A choice calls apply(index) when it
     * differs from current() and allowed(index), if given, is nonzero; the engine stores
     * nothing, calls no .changed and requests no save (apply owns its effects, as on
     * the X70). */
    const struct xpp_menu_choices *dynamic_choices;
    unsigned int choice_capacity;
    /* Pages, one level: an item with .page and a supported .parent list (except I.Q.,
     * whose pages flatten) and no values opens a sub-list; an item with
     * .parent_item naming such an item (and no .parent) is a row of that sub-list, with
     * the same value popup as a list row. A page with no row to show is hidden in its list;
     * its rows may come after the tables were built (computed rows). */
    const struct xpp_menu_item *parent_item;
    const struct xpp_menu_page *page;
    /* Row action (the X70's .activate): MENU/OK or RIGHT pressed on the item's row calls
     * activate(item, 0x10) on the `ui` task before stock routes the key. It returns -1 to
     * let stock proceed (a value row then opens its popup, a page row its page),
     * X70_MENU_KEY_TO_STOCK(code) to pass the key on rewritten as `code`, or any other
     * value to consume the key; its repeats and release follow the press. An item with
     * .activate and no values is an action row: no value, no popup, no Fn/Q row, and -1
     * consumes the key too (there is nothing to open). An item whose choices have .opens is
     * a value row or an action row as that says. */
    int (*activate)(const struct xpp_menu_item *item, int event);
    /* Row icons retain the stock text presentation. A permanent text resource from
     * value_resource_fn supplies the list's current-value caption. */
    unsigned int icon_resource;
    unsigned int (*icon_resource_fn)(const struct xpp_menu_item *item);
    unsigned int (*value_resource_fn)(const struct xpp_menu_item *item);
    /* Shared native-list declarations. Context belongs to a row and is installed
     * before opening a reusable page. Invisible rows are omitted, headings are
     * disabled, and dynamic labels are evaluated on the UI task. */
    unsigned int context;
    unsigned int heading;
    int (*visible)(const struct xpp_menu_item *item);
    const char *(*label_text)(const struct xpp_menu_item *item);
    const struct xpp_menu_item *open_page;
    const struct xpp_menu_item *choice_values;
    unsigned int (*choice_resource_fn)(const struct xpp_menu_item *item, unsigned int index);
    /* Direct Fn press, as on X70: no chooser and no Q tile. An item with only
     * this callback may omit a parent; it appears only in the Fn assignment list.
     * A row may also supply .activate independently. */
    void (*fn_action)(const struct xpp_menu_item *item);
    /* Optional fixed Q artwork per choice; the array lives for the image lifetime. */
    const unsigned int *quick_icons;
    /* Optional XPP Fn-list placement and stable action identity. The
     * encoded anchor is 1 + a stock FUNCTION (Fn) row key; zero appends the
     * item after the stock list. This moves only the displayed row: stock keys
     * remain unchanged. The shared menu library persists nonzero action
     * identities in its single controls.function settings section. */
    unsigned int fn_after_key;
    unsigned int fn_action_identity;
    /* XPP_MENU_SETUP_AFTER_KEY(key): place this item's list row after a stock row.
     * Only supported on a direct stock-list parent; zero keeps appended order. */
    unsigned int setup_after_key;
    /* A weak parent_item may be absent from a selection. Omit this row before
     * collecting or validating entries when neither parent resolves. */
    unsigned short optional_parent;
    /* Stock's SET-UP RESET puts this row back to its default; on a page, all the rows of the page. Read on a target
     * with XPP_MENU_RESET (README "Stock's menu resets"). */
    unsigned short set_up_reset;
#ifdef XPP_MENU_DRAW_LABEL
    /* Target-header switch (off by default): the text the draw hook shows for value `value`'s label, or 0 for the label
     * as built; *dim set to 1 draws it dimmed (mid gray, the row stays active). Called as the label is drawn (no state,
     * no tick); runs in the menu's draw path, so it must be short and must not write settings. */
    const char *(*draw_label)(const struct xpp_menu_item *item, unsigned int value, int *dim);
#endif
#ifdef XPP_MENU_DYNAMIC
    /* Target-header switch (off by default; fields above keep their offsets): a row of the menu only. An item
     * with values and menu_only has its list or page row and value popup but no Fn or Q row (recipes' RECIPES
     * row on the I.Q. list, whose value is the loaded recipe and whose .activate opens a dynamic page). */
    unsigned int menu_only;
#endif
    /* Select which assignment catalogs omit this row. Its menu placement
     * and available values remain independent of these flags. */
    unsigned int assignment_exclusions;
    unsigned int assignment_title_resource; /* optional XPP_MENU_TEXT_WORD for the Fn and Q assignment title */
    const char *(*quick_value_text)(const struct xpp_menu_item *item, unsigned int value);
    /* An action no menu lists (Fn only): the stock list (XPP_MENU_SETUP_*) an
     * assignment sheet with tabs files it under. */
    unsigned int assignment_list;
};
enum { XPP_MENU_EXCLUDE_FN = 1u, XPP_MENU_EXCLUDE_Q = 2u };
#if defined(XPP_MENU_ROW_VISIBLE) && defined(XPP_MENU_IQ_PAGES)
/* On the ui task, with no menu open: every page's rows again from the items' visible() and their titles again from
 * label_text (both are otherwise read once, at the boot table walk, before the card is read). 0 done, -1 not yet built
 * or a menu is open (nothing changed). */
int xpp_menu_pages_refresh(void);
#endif
/* Rebuild the known parent when a committed choice can change its rows.
 * The native cursor may be on another table while Focal owns the page. */
void xpp_menu_refresh_committed_page(const struct xpp_menu_item *page);

#define XPP_MENU_FN_AFTER_KEY(key) ((unsigned int)(key) + 1u)
/* A feature's .fn_after names a stock Fn row by its X70 key + 1. The key of PREVIEW DEPTH OF FIELD (4 there)
 * differs between bodies; a body whose Fn list has another key for it names it in its target. */
#ifndef XPP_FN_KEY_PREVIEW_DEPTH
#define XPP_FN_KEY_PREVIEW_DEPTH 4
#endif
#define XPP_MENU_FN_AFTER_X70(after) ((after) == 5 ? XPP_MENU_FN_AFTER_KEY(XPP_FN_KEY_PREVIEW_DEPTH) : (after))

/* Shared controls.function settings support. `function_slot` is FUNC1_SET ..
 * FUNC8_SET minus FUNC1_SET. Only lib/menu calls these functions; mod clients
 * identify their direct Fn action in the item's `fn_action_identity` field. */
int xpp_menu_fn_assignment_restore(unsigned int function_slot,
                                   const struct xpp_menu_item *item);
const struct xpp_menu_item *xpp_menu_fn_action_item(unsigned int identity);
/* Whether `controls.function` names a direct action of this card for the slot. */
int xpp_menu_fn_assignment_saved(unsigned int function_slot);
/* Resolve a visible direct Fn assignment in idle REC on the UI task. */
const struct xpp_menu_item *xpp_menu_direct_fn_item(unsigned int key);
void xpp_menu_fn_assignment_selected(unsigned int function_slot,
                                     const struct xpp_menu_item *item);
void xpp_menu_fn_assignment_checkpoint(void);
void xpp_menu_fn_assignment_loaded(void);
void xpp_menu_fn_assignment_restore_checkpoint(unsigned int function_slot);

/* Text for resource records a mod adds to stock menu tables itself (for
 * example new rows in a stock picker). XPP_MENU_TEXT declares the text and
 * XPP_MENU_TEXT_WORD(name), a link-time constant, goes in the record's
 * message word; the library's osd_line_object_draw hook draws the text in
 * place of a stock message. ASCII; the row's stock font and width apply. */
struct xpp_menu_text {
    unsigned int magic;     /* XPP_MENU_TEXT_MAGIC */
    const char *text;
};
enum { XPP_MENU_TEXT_MAGIC = 0x54787058 };   /* "XpxT" */

#define XPP_MENU_TEXT(name, string) \
    __attribute__((used, aligned(4))) \
    const struct xpp_menu_text name = { XPP_MENU_TEXT_MAGIC, string }

/* An optional native artwork prefix on a single-line menu caption. */
struct xpp_menu_icon_text {
    struct xpp_menu_text label;
    unsigned int icon;
};
enum { XPP_MENU_ICON_TEXT_MAGIC = 0x49787058 };   /* "XpxI" */

#define XPP_MENU_ICON_TEXT(name, string, icon_word) \
    __attribute__((used, aligned(4))) \
    const struct xpp_menu_icon_text name = {{ XPP_MENU_ICON_TEXT_MAGIC, string }, icon_word }
/* The word is the declaration's address plus the target's XPP_DECLARED_TEXT_BIAS (the layout
 * generated from the target's menu_layout.text_words). */
#define XPP_MENU_TEXT_WORD(name) ((unsigned int)&(name) + XPP_DECLARED_TEXT_BIAS)

/* UTF-8 text named by a mod's label or XPP_MENU_TEXT_WORD, or 0 for a stock resource. */
const char *xpp_menu_word_text(unsigned int word);
#ifdef FM_XT20_STOCK_MENU
enum { XPP_QUICK_TEXT_SIZE = 24, XPP_QUICK_TEXT_ICON_HEIGHT = 22, XPP_QUICK_TEXT_GAP = 5 };
/* The live caption and optional glyph of a tagged Q value. */
const char *FM_XppMenu_quickText(unsigned int word, unsigned int *icon);
/* A Q value's setting badge: the item's live row icon (its logo), else its icon. */
unsigned int FM_XppMenu_quickBadge(unsigned int word);
int FM_XppMenu_quickIsLiveSummary(unsigned int word);
unsigned int FM_XppMenu_singleLine(char *out, unsigned int capacity, const char *text);
#endif
/* The icon a list row draws beside its caption, or 0 (a 0xff artwork id, as stock's icon
 * readers take it): the icon of a caption word that is an XPP_MENU_ICON_TEXT declaration, or
 * else the list's own icon word, the Fn chooser's (1) and the Q value list's (4). `resource`
 * is the row's stock record (struct menu_resource) in `table`. Stock rows whose captions begin
 * with a font pictogram answer like a row without one; their text draws the icon. */
unsigned int xpp_menu_row_icon(const void *table, const void *resource);
/* The icon a mod's row on the BKT SETTING page begins with (menu_entries.c); 0 for any other row. */
unsigned int xpp_menu_bkt_row_icon(unsigned int key);

/* The icon a row's item or entry declares (icon_resource; a Q/Fn entry's
 * quick_list_icon / fn_icon), 0 when none. Answers for a row whose record holds no
 * icon word, e.g. a page item's row. */
unsigned int xpp_menu_row_key_icon(const void *table, unsigned int key);
/* The icon of the item whose assignment_title_resource is `word`, 0 when none. */
unsigned int xpp_menu_title_icon(unsigned int word);
/* Current key displayed by the menu, including registered stock-choice extensions. */
unsigned int xpp_menu_effective_key(unsigned int property);
/* Stock key to use when checking the availability of a displayed key. */
unsigned int xpp_menu_availability_key(unsigned int property, unsigned int key);
/* Read-only view of lib/menu's current table. Rows are indexed by the native
 * table; state 3 is hidden, while state 2 remains visible but not selectable. */
const void *xpp_menu_current_table(void);
/* Whether the open menu is stock's Q screen, by the table ID the open node records. */
int xpp_menu_quick_screen_open(void);
unsigned int xpp_menu_current_raw_row_count(void);
unsigned int xpp_menu_current_visible_row_count(void);
unsigned int xpp_menu_current_visible_row(unsigned int visible_row);
unsigned int xpp_menu_current_visible_cursor(void);
int xpp_menu_current_row_visible(unsigned int raw_row);
int xpp_menu_current_row_selectable(unsigned int raw_row);
/* X-T3 and X-T2: the row key the Fn button list shows for the button whose FUNCx property is
 * property, an entry's key while it owns the button, else 0. */
unsigned int xpp_menu_fn_list_key(unsigned int property);
/* X-Processor 4: nonzero while an entry owns the Fn button being pressed in REC, so the Fn
 * dispatch takes the case that opens the chooser. */
int xpp_menu_fn_dispatch_owned(void);
/* The entry assigned to the Fn button of stock index index, or -1; and the entry the next Fn press opens in place of
 * the pressed button's (-1: none; lib/menu clears it when the chooser opens). */
int xpp_menu_fn_index_owner(unsigned int index);
extern volatile int xpp_menu_fn_virtual_entry;

/* The entry whose chooser is open, or 0. */
const struct xpp_menu_entry *xpp_menu_chooser_entry(void);
/* The X70_MENU_ITEM whose chooser is open, or 0. */
const struct xpp_menu_item *xpp_menu_chooser_item(void);

/* Stock-row rules (lib/menu's XPP_MENU_ROW_GREY / XPP_MENU_ROW_HIDE target-header switches,
 * off unless a target header turns them on). Any number of mods may declare one; the link
 * collects them (`.xpp.menu_rows.*`, sorted by name). With properties and values as
 * menucom_request takes them (property 6: a list of menu items, value: the row's item key):
 *   gray(property, value): nonzero shows the stock row disabled (asked at every query);
 *   hide(property, value): nonzero removes the row from a SET-UP list (asked once, when the
 *     list is first drawn). Either may be 0. */
struct xpp_menu_row_rule {
    int (*grey)(unsigned int property, unsigned int value);
    int (*hide)(unsigned int property, unsigned int value);
    int (*matches)(const void *table, unsigned int key);
    int (*open)(void);
    int (*enable)(unsigned int property, unsigned int key);
};
#define XPP_MENU_ROW_RULE(name, grey_fn, hide_fn) \
    const struct xpp_menu_row_rule name \
    __attribute__((section(XPP_MENU_ROW_SECTION_(name)), used, aligned(4))) = { grey_fn, hide_fn, 0, 0, 0 }
/* Open a dynamic page from an existing stock row. The matcher may also be
 * queried by a presenter before stock reaches the row. */
#define XPP_MENU_STOCK_OPENER(name, matches_fn, open_fn, enable_fn) \
    const struct xpp_menu_row_rule name \
    __attribute__((section(XPP_MENU_ROW_SECTION_(name)), used, aligned(4))) = { 0, 0, matches_fn, open_fn, enable_fn }
int xpp_menu_stock_row_has_opener(const void *table, unsigned int key);

#ifdef XPP_MENU_ROW_GREY
/* An item's row key in its parent list (the value menucom_request is asked with for property 6),
 * or 0 when the item is not on the card or the tables are not built yet (the boot's first
 * menu-table lookup builds them). */
unsigned int xpp_menu_item_row_key(const struct xpp_menu_item *item);
/* Whether list row `key` is one of lib/menu's items with its own .activate (a mod screen: OK and
 * RIGHT run it rather than opening a value chooser). 0 for stock and entry rows and before the
 * tables are built. A front end that draws value choosers itself leaves such a row to stock. */
int xpp_menu_item_row_has_activate(unsigned int key);
/* Whether a mod entry (a direct action or a value chooser) owns the Fn button of property in REC,
 * so that the press belongs to the engine's press hook. */
int xpp_menu_fn_press_owned(unsigned int property);
/* Nonzero when a mod's XPP_MENU_ROW_RULE gray answers nonzero for (property, value); stock's
 * own availability is not asked. A gray rule may call it for another row. */
int xpp_menu_row_greyed(unsigned int property, unsigned int value);
#endif
/* An XPP_MENU_ENTRY's row key in its list, or 0 when the entry is not on the
 * card or the tables are not built yet. */
unsigned int xpp_menu_entry_row_key(const struct xpp_menu_entry *entry);
/* An item page's row key in its list (PAGE_ITEM + its page), or 0 when the
 * item is not a page of this card, its page has no rows, or the tables are
 * not built yet. An X-T20 I.Q. page names its row
 * this way; a value item's key comes from xpp_menu_item_row_key. */
unsigned int xpp_menu_item_page_row_key(const struct xpp_menu_item *item);
/* Run action row `key`'s .activate, as MENU/OK on its row in stock's menu does, for a front end
 * that draws the list itself. 1 when it ran. */
int xpp_menu_run_action_row(unsigned int key);

#ifdef XPP_MENU_LAYOUT
/* The declaration behind an engine-owned list row key, or zero for a stock row. */
const struct xpp_menu_item *xpp_menu_item_of_row_key(unsigned int key);
/* 1 when the row key names an action row: an item with .activate and no values, whose
 * MENU/OK the engine hands to the item and stock never sees (BOOT SETUP's MANUAL and
 * AUTOMATIC). Stock leaves its table and row in place without opening a dialog. */
int xpp_menu_row_is_action(unsigned int key);
#ifdef FM_XPP_NATIVE_FOCAL_MENU
const char *xpp_menu_row_identity(unsigned int key);
#endif
#ifdef XPP_MENU_IQ_PAGES
/* The published page behind an item, including open_page aliases. */
const struct menu_table *xpp_menu_item_page_table(const struct xpp_menu_item *item);
#endif
#endif

#ifdef FM_XT20_STOCK_MENU
/* UI-task access to lib/menu tables for the Focal front end. */
void xpp_menu_set_focal_page_opener(const struct xpp_menu_item *opener);
/* Builds the rows of opener's page again, as stock's push does; call as the page opens. */
void xpp_menu_refresh_opened_page(const struct xpp_menu_item *opener);
enum xpp_menu_focal_table {
    XPP_MENU_FOCAL_OTHER, XPP_MENU_FOCAL_PAGE, XPP_MENU_FOCAL_DYNAMIC_PAGE,
    XPP_MENU_FOCAL_CHOICES, XPP_MENU_FOCAL_CAPTION, XPP_MENU_FOCAL_NATIVE_SCREEN,
};
enum xpp_menu_focal_table xpp_menu_focal_table_kind(const struct menu_table *table);
int xpp_menu_focal_prepare_choices(const struct menu_table *table);
int xpp_menu_focal_choice_allowed(const struct menu_table *table, unsigned int key);
int xpp_menu_focal_choice_requires_confirmation(const struct menu_table *table);
const char *xpp_menu_focal_choice_text(const struct menu_table *table, unsigned int key);
void xpp_menu_focal_commit_choice(const struct menu_table *table, unsigned int key);
#endif

#ifdef XPP_MENU_DYNAMIC
/* Dynamic pages (lib/menu XPP_MENU_DYNAMIC target-header switch, off by default; README "Dynamic pages"): I.Q.
 * pages whose rows a mod serves at run time, the X70's card pages that change in place (recipes: RECIPES, an open
 * group, a recipe's page, a confirmation). One mod on a card defines xpp_menu_dynamic_pages (weak here). Page d is
 * a list table of the I.Q. list's own screen (index 0x32, property 6, 8 rows a screen), like an I.Q. page, that
 * stock pushes and pops; its parent is the table it was opened from. Rows are built when the page opens:
 *   count()          rows now (at most .capacity; a page always shows at least one row: give it one);
 *   label(row)       the row title, any length (drawn as text each frame from the pointer read at the last
 *                    build or xpp_menu_dynamic_refresh; the buffer must stay valid);
 *   value(row)       the row value (right column), or 0 for a row without one;
 *   gray(row)        nonzero: drawn disabled (optional);
 *   title()          the page title;
 *   initial()        the cursor row when the page opens (optional; 0);
 *   activate(row, key) on the `ui` task for MENU/OK (1) and RIGHT (5), and for the keys in .keys (bit per code:
 *                    2 UP, 3 DOWN, 4 LEFT, 9 BACK), before stock routes the key; row is the cursor row. It answers:
 *     XPP_MENU_DYN_STOCK      stock routes the key (for 1/5: consumed, a dynamic row opens no popup);
 *     XPP_MENU_DYN_CONSUME    nothing more happens;
 *     XPP_MENU_DYN_OPEN(d)    page d is built and pushed (its parent: this page);
 *     XPP_MENU_DYN_UP         up one level, as LEFT;
 *     XPP_MENU_DYN_EXIT       the menu closes, as DISP/BACK on the I.Q. list;
 *     XPP_MENU_DYN_OPEN_TABLE the stock table in xpp_menu_dynamic_table (set just before) is pushed, as RIGHT on a
 *                             stock row with that child (its parent stays its own: LEFT returns to the stock list).
 * An item's .activate may answer XPP_MENU_DYN_OPEN(d) too: page d opens from its row (its parent: the item's list
 * or page). The engine stores nothing and requests no save for dynamic rows. */
struct xpp_menu_dynamic {
    unsigned int capacity, keys;
    unsigned int (*count)(void);
    const char *(*label)(unsigned int row);
    const char *(*value)(unsigned int row);
    int (*grey)(unsigned int row);
    const char *(*title)(void);
    unsigned int (*initial)(void);
    int (*activate)(unsigned int row, unsigned int key);
    /* Optional, the X70's row icons (x100f-212). icon(row): an icon ID (0xff......, e.g. a film's 36x36 picker icon)
     * drawn in an icon column before the label, 0 for an empty column, XPP_MENU_DYN_NO_ICON_COLUMN for a row without
     * the column. Asked at every draw of the label (the uilib task: read only, no locks), never cached, so a reload or
     * a reorder cannot leave a stale icon on a row. value_icon(row): an icon ID shown as the row's value instead of
     * its text (stock's value pictogram, e.g. FILM SIMULATION's 150x42 strip), or 0; read with the value text (build,
     * refresh). Both IDs go through stock's icon_data, so a FILM ICONS pack answers them. */
    unsigned int (*icon)(unsigned int row);
    unsigned int (*value_icon)(unsigned int row);
    /* Optional (x100f-entries): item(row) names the X70_MENU_ITEM (with values) whose row this is, or 0 for one of the
     * page's own rows. An item row is that item's row as on an engine page: its label (label_text when set), its value
     * and its stock value popup (the same records an item's popup on a static page uses: staged preview on every cursor
     * move, DISP/BACK back to the value it opened with, MENU/OK keeps it; a choice stores as the item's list row does).
     * label, value, value_icon and activate are not asked for it (MENU/OK and RIGHT open the popup; the .keys codes
     * still reach activate), gray still is. The engine asks item(row) for rows 0 .. capacity - 1 when it prepares (the
     * boot table walk, before the card is read), so it must answer from link-time data then, and every item it names
     * takes no entry: no Fn or Q row, no list row, no XPP_MENU_ENTRIES_MAX slot. Its choices take value-pool slots
     * (XPP_MENU_VALUE_POOL), capacity + 1 per row. */
    const struct xpp_menu_item *(*item)(unsigned int row);
    /* A confirmation or editor that retains its native presentation. */
    unsigned int native_screen;
    int (*heading)(unsigned int row);
    int (*value_differs)(unsigned int row);
    /* Override whether a dynamic row navigates to another screen. */
    int (*opens)(unsigned int row);
    /* Choices of the items item() names that are not X70_MENU_ITEMs, all rows together. The build check
     * (mod_menu_manifest_xpp.py) counts registered items itself and cannot see these. */
    unsigned int unregistered_choices;
};
int xpp_menu_focal_dynamic_row_opens(const void *table, unsigned int row, int fallback);
int xpp_menu_focal_dynamic_row_heading(const void *table, unsigned int row);
int xpp_menu_focal_dynamic_row_differs(const void *table, unsigned int row);
unsigned int xpp_menu_focal_dynamic_row_icon(const void *table, unsigned int row);
#define XPP_MENU_DYN_NO_ICON_COLUMN 1u
#define XPP_MENU_DYN_STOCK (-1)
#define XPP_MENU_DYN_CONSUME 0
#define XPP_MENU_DYN_OPEN(d) (0x1000 + (int)(d))
#define XPP_MENU_DYN_UP 0x2000
#define XPP_MENU_DYN_EXIT 0x2001
#define XPP_MENU_DYN_OPEN_TABLE 0x2002
extern const void *volatile xpp_menu_dynamic_table;
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_pages[] __attribute__((weak));
extern const unsigned int xpp_menu_dynamic_page_count __attribute__((weak));
/* A second owner's pages (aspect-ratio's EDIT ASPECT RATIOS), numbered after the first owner's: its page k is
 * page xpp_menu_dynamic_extra_base() + k for XPP_MENU_DYN_OPEN and the calls below. */
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_extra_pages[] __attribute__((weak));
extern const unsigned int xpp_menu_dynamic_extra_page_count __attribute__((weak));
unsigned int xpp_menu_dynamic_extra_base(void);
/* A third owner's pages (hide-films' HIDE FILMS), numbered after the second owner's. */
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_third_pages[] __attribute__((weak));
extern const unsigned int xpp_menu_dynamic_third_page_count __attribute__((weak));
unsigned int xpp_menu_dynamic_third_base(void);
/* A fourth owner's pages and a fifth's (menu-order's FILM EFFECTS), numbered after the
 * third's in that order. */
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_fourth_pages[] __attribute__((weak));
extern const unsigned int xpp_menu_dynamic_fourth_page_count __attribute__((weak));
unsigned int xpp_menu_dynamic_fourth_base(void);
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_fifth_pages[] __attribute__((weak));
extern const unsigned int xpp_menu_dynamic_fifth_page_count __attribute__((weak));
unsigned int xpp_menu_dynamic_fifth_base(void);
/* A seventh owner's pages (tone-effects' MONOCHROMATIC COLOR and its -9..+9 picker), numbered after the fifth's. */
extern const struct xpp_menu_dynamic *const xpp_menu_dynamic_seventh_pages[] __attribute__((weak));
extern const unsigned int xpp_menu_dynamic_seventh_page_count __attribute__((weak));
unsigned int xpp_menu_dynamic_seventh_base(void);
/* Film Editor owns pages after the stock-feel effects and recipe providers. */
extern const struct xpp_menu_dynamic *const FM_FilmEditor_pages[] __attribute__((weak));
extern const unsigned int FM_FilmEditor_pageCount __attribute__((weak));
unsigned int FM_Menu_filmEditorBase(void);
/* Re-read the open pages' labels, values, greys and titles (ui task). */
void xpp_menu_dynamic_refresh(void);
/* Build page d again (ui task) while it is the open table or not open at all; 0 otherwise. */
int xpp_menu_dynamic_rebuild(unsigned int d);
/* The dynamic page that is the open table (-1: none), and its cursor row. */
int xpp_menu_dynamic_open(unsigned int *row);
/* Nonzero while page d is the open table or below it (opened, not yet popped). */
int xpp_menu_dynamic_in_use(unsigned int d);
/* The item whose row the cursor is on in the open list or page (0: a stock row, a dynamic row, none). */
const struct xpp_menu_item *xpp_menu_cursor_item(void);
/* Queue a key press and release for the ui task (post.c; 1 MENU/OK, 4 LEFT, 5 RIGHT, 9 DISP/BACK): the press goes when
 * none of the camera's keys is down and the REC menu is still up (dropped otherwise, or after XPP_MENU_KEY_DEFER_MS).
 * 0 queued, -16 full. */
int xpp_menu_post_key(unsigned int code);
#endif

#if defined(XPP_MENU_DYNAMIC) || defined(XP4_TARGET)
/* Run check on the UI task immediately before delivering the press. If it
 * refuses, discard the entire key pair. Only one checked press can wait. */
int xpp_menu_post_checked_key(unsigned int code, int (*check)(void));

/* Stock context for actions which leave a playback list, or stay on
 * Connection Settings. A closed menu can still retain its last cursor. */
struct xpp_menu_position { unsigned int table, row; };
int xpp_menu_playing(void);
int xpp_menu_playback_mode(void);
int xpp_menu_playback_pending(void);
int xpp_menu_connection_open(void);
int xpp_menu_playback_position(struct xpp_menu_position *out);
/* Return a distinct held-key bit for each stick direction and push.
 * Translate the four cardinal directions and push to the matching button. */
unsigned int xpp_menu_stick_button(unsigned int *code);
void xpp_menu_redraw_overlay(void);
#endif

#ifdef XPP_MENU_RELABEL
/* Copy a catalog item's value labels again from its label() (lib/menu XPP_MENU_RELABEL). */
int xpp_menu_relabel(const struct xpp_menu_item *item);
/* Optional (weak, defined by a body's front end): the value labels changed after the engine's first
 * build, so a front end that caches row text (Focalized UI's per-tab rows) redraws. Runs on the ui task. */
void xpp_menu_labels_changed(void);
struct xpp_menu_entry;
/* An XPP_MENU_ENTRY's values again (count 1 .. XPP_MENU_VALUES; labels from format/values, Q icons from
 * quick_icons, 0 there = the value text), ui task, none of its tables open: 0, -16 open, -1 not on the card. */
int xpp_menu_entry_recount(const struct xpp_menu_entry *entry, unsigned int count);
/* Rebuild an engine list's rows after an item's visible() changed, in its setup_after_key
 * order, and tell the front end to redraw. The `ui` task, from an apply; 0 done, -1 not
 * built yet or not an engine list. */
int xpp_menu_list_refresh(const struct xpp_menu_list *node);
#endif

#ifdef XPP_MENU_LAYOUT
/* Card menu layout (lib/menu XPP_MENU_LAYOUT target-header switch, off by default; README
 * "Layout"). One mod on a card (menu-order) may define xpp_menu_layouts: per stock list, the
 * order its rows take, stock and mod rows alike, with placeholder rows for features not on
 * the card. lib/menu applies it once, when it first copies the lists (the boot table walk's
 * first menu_table_by_key), to its own row and resource copies only. A layout row places:
 *   stock        the stock row whose child table this is (if the list has it), or, for
 *                XPP_MENU_LAYOUT_STOCK, every stock row not placed yet, in their order;
 *   item         every row of this item: its own row, its page's row, or, for a flat page,
 *                the rows of every item under it (a weak reference: 0 when not linked);
 *   entry        the row of this XPP_MENU_ENTRY (weak reference);
 *   with_next    nonzero: this row and the next are alternatives for one slot (a group runs to
 *                the first row without it); the group's placeholder is its last row's, shown
 *                only when no row of the group placed anything;
 *   placeholder  when the group placed nothing: a row with this text, shown disabled
 *                (menucom_request answers 2), with no value, no popup, no Fn or Q row; MENU/OK
 *                and RIGHT on it are consumed, and no setting is read or written for it.
 * Rows no layout row places follow in the order they had. Two lists exist only for
 * placeholder rows (no item may name them). */
enum {
    /* The REC menu's AF/MF tab (target-header switch XPP_MENU_AFMF; README "The AF/MF tab"): an I.Q.-shaped list
     * (property 6, 8 rows a screen, label in word 1) whose rows items (parent xpp_menu_afmf_node), pages a layout
     * places there and placeholders may join, up to XPP_MENU_AFMF_EXTRA rows. */
    XPP_MENU_SETUP_USER = XPP_MENU_SETUP_AFMF + 1,
    XPP_MENU_SETUP_SHOOTING,
    /* The BKT1/BKT2 SETTING page's rows (CUSTOM SETTINGS BKT): a binding library the
     * custom-settings-bkt mod supplies as xpp_menu_bkt_list. */
    XPP_MENU_SETUP_BKT,
#ifdef FM_XT20_STOCK_MENU
    XPP_MENU_SETUP_RAW_CONVERSION,
    XPP_MENU_LAYOUT_LISTS = XPP_MENU_SETUP_RAW_CONVERSION,
#elif defined(XPP_MENU_AFMF)
    XPP_MENU_LAYOUT_LISTS = XPP_MENU_SETUP_LISTS + 2,
#else
    XPP_MENU_LAYOUT_LISTS = XPP_MENU_SETUP_LISTS + 1,
#endif
    XPP_MENU_PLACEHOLDERS = 32,                         /* placeholder rows per card, all lists */
};
#ifdef FM_XT20_STOCK_MENU
extern struct xpp_menu_list xpp_menu_user_node;
extern struct xpp_menu_list xpp_menu_shooting_node;
#endif
#define XPP_MENU_LAYOUT_STOCK ((const void *)1)
struct xpp_menu_layout;
struct xpp_menu_layout_row {
    const void *stock;
    const struct xpp_menu_item *item;
    const struct xpp_menu_entry *entry;
    const struct xpp_menu_text *placeholder;
    unsigned int with_next;
#ifdef XPP_MENU_IQ_PAGES
    const struct xpp_menu_layout *page;         /* a page layout: that page's row (see below) */
#endif
};
struct xpp_menu_layout {
    unsigned int list;                          /* an XPP_MENU_SETUP_* list, or XPP_MENU_LAYOUT_PAGE */
    const struct xpp_menu_layout_row *rows;
    unsigned int count;
#ifdef XPP_MENU_IQ_PAGES
    const struct xpp_menu_item *item;           /* a page layout: the page item it orders (weak), or 0 */
    const struct xpp_menu_text *title;          /* a page layout: the page's label and title when .item is
                                                 * not on the card (lib/menu then makes the page) */
#endif
};
#ifdef XPP_MENU_IQ_PAGES
/* Page layouts (lib/menu XPP_MENU_IQ_PAGES target-header switch, off by default). A layout row with
 * .page names a page layout (list XPP_MENU_LAYOUT_PAGE, not in xpp_menu_layouts): the page's row goes
 * there, in the list or page whose layout has that row. The page is .item when that page item is on the
 * card, else a page lib/menu makes with .title as its label and title. A page layout's rows order the
 * page's rows as a list layout orders a list's, with placeholders; the items and entries it names (and
 * the pages its .item rows name) become rows of that page, whatever their declared parent. A page with
 * no item or entry row (and no sub-page with one) gets no row; its slot's placeholder stands in. */
enum { XPP_MENU_LAYOUT_PAGE = 0x100 };
#endif
/* Defined by the card's layout mod; weak here so a card without one keeps the engine order. */
extern const struct xpp_menu_layout xpp_menu_layouts[] __attribute__((weak));
extern const unsigned int xpp_menu_layout_count __attribute__((weak));
/* Debug/tests: placeholder rows shown, and rows the layout placed per list (index list - 1). */
extern volatile unsigned int xpp_menu_layout_placeholders;
extern volatile unsigned int xpp_menu_layout_placed[XPP_MENU_LAYOUT_LISTS];
#endif

/* Fn/Q assignments of entries, for a card's persistence owner (ui task only; menu_entries.c).
 * xpp_menu_assignments_changed (weak, defined by that owner) is called on the ui task after one changed. */
int xpp_menu_assigned(int quick, unsigned int slot);
/* Where the entry an Fn or Q list row `key` assigns stands in the menu: its list (an XPP_MENU_SETUP_*
 * value) and, for a row of a page, that page's label. 0: a stock row. */
struct xpp_menu_assignment_home {
    unsigned int list;
    const char *page;
    unsigned int after_key; /* the stock Fn function it stands after, XPP_MENU_FN_AFTER_KEY, or 0 */
};
int xpp_menu_assignment_home(unsigned int key, struct xpp_menu_assignment_home *out);
const char *xpp_menu_entry_title(unsigned int e);
int xpp_menu_entry_by_title(const char *title);
int xpp_menu_assign_slot(int quick, unsigned int slot, int e);
void xpp_menu_assignments_changed(void);

void FM_xppMenuPreviewStockRow(unsigned int property, unsigned int key);

#endif
