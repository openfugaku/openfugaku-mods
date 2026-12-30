/* Extra rows in stock option lists on the X-Processor Pro 2.11 (README.md).
 *
 * An X70_STOCK_CHOICE adds mod keys to a stock setting. On this body its rows come from
 * three declarations:
 *
 * - a binding library per stock setting (for example menu-stock-choices/quality) defines
 *   `xpp_stock_list_<name>`: the setting, its stock option lists (every table header that
 *   shows the setting's values, through card words on the header's rows and records
 *   pointers) and storage for the copies;
 * - the mod declares the extra rows with XPP_MENU_STOCK_ROWS: per extra key the stock key
 *   it stands on ("like") and its labels. A mod that names a list with no binding on the
 *   card fails to link, and the builder reports `xpp_stock_list_<name>`;
 * - the mod enrolls its X70_STOCK_CHOICE at FM_BootSettings, as on the X70. Enrollment refuses
 *   a choice whose setting has no XPP_MENU_STOCK_ROWS declaration on the card.
 *
 * Each list's records are copied from the stock list at the boot table walk's first table
 * lookup (lib/menu's resources step). At the first menu hook in a menu mode the library adds
 * one row per extra key of an enrolled choice, whose record is the like row's record with
 * its per-row words replaced (labels below). The stock setting only ever holds stock keys. */
#ifndef XPP_MENU_STOCK_H
#define XPP_MENU_STOCK_H
#include "xpp_menu_entries.h"
#include "../../settings/generated/stock_choice_limits.generated.h"
#ifndef XPP_MENU_HEADER_H
#include "xpp_menu_header.h"   /* XPP_MENU_ROWS_OFFSET, XPP_MENU_RESOURCES_OFFSET */
#endif

/* A stock option table's row and 48-byte record (lib/menu/xpp/menu_entries.c). */
struct xpp_stock_row { unsigned int key, child; };
struct xpp_stock_record { unsigned int word[12]; };
enum { XPP_STOCK_ROW_END = 0x7ffffffeu };

/* One stock list: the arrays a set of table headers point at. Headers that share the
 * stock arrays (RECMENU_QUALITY_TBL and its MY MENU copy) share one list. rows is
 * static: the stock rows restated, then XPP_STOCK_ROW_END, then room for `capacity`
 * extra rows and their end. The library checks the restated rows against the stock
 * array before it adds a row, and leaves the list stock when they differ. */
struct xpp_stock_list {
    const struct xpp_stock_row *stock_rows;
    const struct xpp_stock_record *stock_records;
    unsigned int stock_count, capacity;
    struct xpp_stock_row *rows;             /* stock_count + capacity + 1 */
    struct xpp_stock_record *records;       /* stock_count + capacity */
    const char *const *headers;             /* the table headers, null-terminated */
    /* Record words an extra row's labels replace, -1 for none (labels below); every other
     * word stays the like row's. icon_word is a row icon (the Fn chooser's, a picker's),
     * tile_word a Q tile icon, badge_word a list-column badge. */
    signed char text_word, second_word, icon_word, tile_word, badge_word;
    /* For a list with one extension, put it after its carrier row. */
    unsigned char insert_after_like;
    /* Put every extra row directly above its like row (ULTRAFINE above FINE,
     * ULTRAFINE+RAW above FINE+RAW). */
    unsigned char insert_above_like;
    /* Optional display order overriding the insertion rules. This permutes the
     * stock rows followed by the extra keys, with stock_count + capacity entries.
     * Extra keys beyond the shown count are skipped. */
    const unsigned char *order;
    /* The child table every extra row of this list gets; 0 (the default) makes extra rows leaves. A kind-8 popup
     * whose stock rows all have a child (the X-Pro3's MF ASSIST, where STANDARD's is an empty table) lays out as a
     * full page while the cursor row has one and as a narrow leaf popup otherwise, so its extra rows need one too. */
    const void *extra_child;
    /* Optional: one child table per extra row (index = key - the declaration's first key), in place of extra_child;
     * a 0 entry falls back to extra_child. */
    const void *const *extra_children;
};

struct xpp_stock_binding {
    unsigned int setting;                   /* the UI_SETP property of every list */
    const struct xpp_stock_list *lists;
    unsigned int list_count;
    /* A native picker can apply to either of two independently saved properties. */
    unsigned int alternate_setting;
    int (*use_alternate)(void);
    /* apply() stores the extra identity; stock consumes the like row on return. */
    unsigned char forward_apply;
    /* The current value is saved on the SD card independently of C1-C7. */
    unsigned char global_setting;
    /* Keep menu checkpoints and DISP/BACK, but never save or load this choice. */
    unsigned char session_only;
    /* Optional codec for extra rows whose menu keys can move. The decoded key
     * reaches apply() from settings restore, and may be outside the picker. */
    const char *(*encode_choice)(unsigned int key);
    unsigned int (*decode_choice)(const char *name);
    /* Nonzero while stock edits a separate bank through this property. */
    int (*stock_only)(void);
};

/* A stock option table can present keys that encode fewer fields than the
 * stock property. The native setting still receives only its own keys.
 * shown runs only for the stock cursor and drawing readers in REC menus.
 * native_key maps the presented keys for validation and application. */
struct xpp_menu_stock_projection {
    unsigned int property;
    int (*shown)(unsigned int *key);
    void (*native_key)(unsigned int *key);
};

/* XPP_STOCK_BINDING(name, setting, lists): defines xpp_stock_list_<name> in the card's
 * binding table. Every binding's records are copied from stock at the boot table walk's
 * first lookup, whether or not a mod adds rows, because its card words repoint the headers
 * at the copies. */
#define XPP_STOCK_BINDING(name, property, list_array, ...) \
    __attribute__((used, aligned(4), section(".xpp.stock_lists." #name))) \
    const struct xpp_stock_binding xpp_stock_list_##name = { (property), (list_array), \
        sizeof(list_array) / sizeof((list_array)[0]), ##__VA_ARGS__ }

/* An extra key's labels, written into a copy of the like row's record at the list's
 * declared words: text_word gets `text`, second_word `detail` (or `text` when `detail`
 * is 0), both XPP_MENU_TEXT words. If a list has a separate icon word, it can use
 * `plain_text` in place of an icon-prefixed `text`. icon_word gets `icon`, tile_word `tile` and badge_word
 * `badge`, each an XPP_ICON_WORD (or a stock icon ID), and each keeps the like row's word
 * when its field is 0. Every other word is the like row's. */
struct xpp_menu_stock_label {
    const struct xpp_menu_text *text, *detail;
    unsigned int icon, tile, badge;
    const struct xpp_menu_text *plain_text;
};

struct xpp_menu_stock_rows {
    const struct xpp_stock_binding *binding;
    unsigned int first_key, key_count;      /* as the X70_STOCK_CHOICE's */
    const unsigned int *likes;              /* per extra key: a stock key of every list */
    const struct xpp_menu_stock_label *labels;
    /* Optional. The choice's key changed while the stock key underneath stayed the same, so
     * stock sees no change and rebuilds nothing: request that rebuild for `key` (the new
     * remembered key, X70_MOD_VALUE_NONE for none). */
    void (*refresh)(unsigned int key);
    /* Optional: the rows filter the lists are first laid out with (xpp_menu_stock_filter below). */
    int (*hidden)(unsigned int key, unsigned int current);
};

/* Publish a transient, single-list binding during native menu preparation. */
void xpp_menu_stock_layout_transient(const struct xpp_menu_stock_rows *rows,
                                    unsigned int shown, int (*hidden)(unsigned int, unsigned int),
                                    unsigned int current);

/* XPP_MENU_STOCK_ROWS(name, list, first, likes, labels[, .refresh = fn]): rows
 * first .. first + n - 1, n the length of likes; labels has n entries too. */
#define XPP_MENU_STOCK_ROWS(name, list, first, like_keys, row_labels, ...) \
    extern const struct xpp_stock_binding xpp_stock_list_##list; \
    typedef char name##_labels_match[ \
        sizeof(like_keys) / sizeof((like_keys)[0]) == sizeof(row_labels) / sizeof((row_labels)[0]) && \
        !__builtin_types_compatible_p(__typeof__(like_keys), __typeof__(&(like_keys)[0])) ? 1 : -1]; \
    __attribute__((used, aligned(4), section(".xpp.stock_rows." #name))) \
    const struct xpp_menu_stock_rows name = { &xpp_stock_list_##list, (first), \
        sizeof(like_keys) / sizeof((like_keys)[0]), (like_keys), (row_labels), ##__VA_ARGS__ }

/* XPP_MENU_STOCK_FILTER_ONLY(name, list, hidden_fn): a declaration with no extra keys, for a
 * setting whose stock rows a mod only hides. Its lists are built at the first menu hook, without
 * an enrolled choice, with hidden_fn as the filter (xpp_menu_stock_filter replaces it at run
 * time). */
#define XPP_MENU_STOCK_FILTER_ONLY(name, list, hidden_fn) \
    extern const struct xpp_stock_binding xpp_stock_list_##list; \
    __attribute__((used, aligned(4), section(".xpp.stock_rows." #name))) \
    const struct xpp_menu_stock_rows name = { &xpp_stock_list_##list, 0, 0, 0, 0, 0, (hidden_fn) }

/* Stock choices a card can enroll (the card file holds X70_STOCK_CHOICE_CAPACITY values). */
enum { XPP_STOCK_CHOICES = X70_STOCK_CHOICE_CAPACITY };

/* Status bits of xpp_menu_stock_status, which tests assert stay zero. */
enum {
    XPP_MENU_STOCK_NO_ROWS = 1,     /* an enrolled choice with no matching XPP_MENU_STOCK_ROWS */
    XPP_MENU_STOCK_MISMATCH = 2,    /* a binding's restated rows differ from the stock list */
    XPP_MENU_STOCK_BAD_ROWS = 4,    /* a like that is no stock key, an extra key that is one, a duplicate,
                                       a label word outside the record */
    XPP_MENU_STOCK_CAPACITY = 8,    /* more extra rows than a list has room for */
    XPP_MENU_STOCK_FULL = 16,       /* more than XPP_STOCK_CHOICES choices enrolled */
    XPP_MENU_STOCK_FILE_FULL = 32,  /* a value the card file had no room for */
    XPP_MENU_STOCK_REFUSED = 64,    /* x70_settings_apply_stock refused (mode, setting or key) */
    XPP_MENU_STOCK_ODD_KEY = 128,   /* setp_apply_row of a key that is neither stock nor extra */
    XPP_MENU_STOCK_SHOW_REFUSED = 256,  /* xpp_menu_stock_show refused (setting, count or mode) */
};
extern volatile unsigned int xpp_menu_stock_status;

/* X70 stock calls for a choice's callbacks (as declared in the X70 mods):
 * x70_settings_apply_stock(setting, key) applies a stock key through the stock apply
 * routine (setp_apply_row's body, past every hook), as a stock row on the cursor would.
 * It acts only for an enrolled choice's setting with its rows declared, a stock key of its
 * lists and a menu mode (REC, PLAY, SETUP_REC, SETUP_PLAY); otherwise it writes nothing and
 * sets XPP_MENU_STOCK_REFUSED. While the library restores a choice (boot, DISP/BACK) it
 * writes nothing either, by design. x70_settings_current_stock(setting) is the stock row
 * key (setp_effective_get's body). */
void x70_settings_apply_stock(unsigned int setting, unsigned int key);
unsigned int x70_settings_current_stock(unsigned int setting);
/* Paired choices are replayed independently. An apply callback must not
 * change the other choice while stock writes are suppressed. */
int xpp_menu_stock_restoring(void);

/* Observe the X-T20 stock custom-profile copy after its native copy has run.
 * Receives (source, destination, kind); current settings use index 8 and C1-C7
 * use indices 0..6. Observers cannot replace or reject the stock operation. */
typedef void xpp_menu_stock_profile_copy_observer_fn(unsigned int source, unsigned int destination,
                                                     unsigned int kind);
int xpp_menu_stock_profile_copy_observe(xpp_menu_stock_profile_copy_observer_fn *observer);

/* Rows shown at run time: only the first `shown` extra keys of setting's XPP_MENU_STOCK_ROWS
 * appear in its lists (shown <= the declaration's key count; all of them until a call).
 * An extra row's record is the like row's with the labels as declared, so a label's
 * XPP_MENU_TEXT may point at a buffer the mod fills before it shows the row; the call lays
 * each built list out again (with the filter below). Before the rows are built it sets the count they are
 * built with. It acts before that or in REC (no list open); otherwise, or for a setting
 * without a declaration or a count above it, it changes nothing, sets
 * XPP_MENU_STOCK_SHOW_REFUSED and returns -1. Hidden keys stay extra keys of the choice:
 * the library still routes them to its callbacks: a card-file value restored at start
 * reaches apply() whether or not its row is shown, and when a call shows more rows, a
 * stored value among the newly shown keys that the choice does not hold is applied again
 * (stock writes suppressed, as at start), so a choice whose keys appear later (films loaded
 * from the card) gets its saved value back. A choice's current() must not return a hidden
 * key: the readers of the list search its shown rows for it. Hiding rows is refused while
 * a list can be open (outside REC), so no open cursor stands on a row that disappears. */
int xpp_menu_stock_show(unsigned int setting, unsigned int shown);

/* 1 and the extra key in `*key` while setting's choice holds one, else 0 and `*key` unchanged. */
int xpp_menu_stock_extra(unsigned int setting, unsigned int *key);

/* Stock keeps `setting` once for each position of the camera (a FILM SIMULATION for each group of
 * mode dial positions), and its getter reads the one of the position in use. Call it after the
 * setting's choice enrolled. The choice's remembered() then answers its key at every position, while
 * current() answers none where the position's own value is not the one the choice stands on. So a
 * turn of the dial changes nothing that is saved, and a checkpoint (stock's, or xpp_menu_stock_kept)
 * that finds a stock row kept at a position where the choice was remembered but not current puts the
 * remembered key back (apply() with stock writes suppressed): the rows applied there were that
 * position's own value, as stock leaves the other positions' value alone. An extra row kept there
 * is a new choice. Without this call a choice is never treated so. */
void xpp_menu_stock_positions(unsigned int setting);

/* Stock has put `setting` back to its default without its menu's apply routine (FM_StockMenuReset): the choice is
 * cleared as a stock row picked in the list clears it, and the card keeps none. At every position of the camera, as
 * stock's reset is. On the `ui` task. */
void xpp_menu_stock_reset(unsigned int setting);

/* Rows hidden at run time, stock rows included (HIDE FILMS): `hidden(key, current)` nonzero
 * takes the row of `key` out of every list of setting's binding; `current` is the key the
 * setting shows (the choice's extra key while current() returns one, else the stock key), whose
 * row a filter keeps so the readers find it. A row with a child table (FILM SIMULATION's ACROS
 * and MONOCHROME) leaves with its children. A filter sees the shown extra keys only, and the
 * keys themselves stay valid: the setting's apply, restore and card value treat a hidden key
 * as before.
 *
 * xpp_menu_stock_filter stores the filter (any task; 0 removes it) and lays nothing out: the
 * build does, and then xpp_menu_stock_relayout, on the `ui` task, when the filter's answers
 * change. A layout is made only in a menu mode while no list of the binding is the open table
 * (menu_node +0, which keeps a closed list's table until another opens); otherwise it waits for
 * stock's next checkpoint (bank_snapshot(0): menu open, popup open, MENU/OK) with no list of the
 * binding open, which also lays the lists out again once the shown key moved (a filter-only
 * declaration's lists too). A page that reads the lists without stock's menu (Focalized UI's
 * picker) calls xpp_menu_stock_relayout before it reads them. Both return -1
 * for a setting without an XPP_MENU_STOCK_ROWS declaration (or, relayout, without a filter),
 * and relayout returns 1 while the layout waits, 0 when done (or left to the build). */
typedef int xpp_menu_stock_hidden_fn(unsigned int key, unsigned int current);
int xpp_menu_stock_filter(unsigned int setting, xpp_menu_stock_hidden_fn *hidden);
int xpp_menu_stock_relayout(unsigned int setting);

#endif
