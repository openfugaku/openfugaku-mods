/* Extra rows in stock option lists on the X-Processor Pro 2.11 (README.md, xpp_menu_stock.h).
 *
 * lib/menu's X-T20 engine (lib/menu/xpp/menu_entries.c) owns the stock entries a value list
 * goes through and calls the functions below from its hooks, only in the menu modes
 * (REC, PLAY, SETUP_REC, SETUP_PLAY). They are weak there, so a card without this library
 * runs the engine unchanged. For a setting S with an enrolled X70_STOCK_CHOICE:
 *
 * - xpp_menu_stock_copy(): from the engine's resources step (the boot table walk's first
 *   lookup, in every mode, as the engine copies its own lists' records): every binding's
 *   records from the stock records, a write of library memory only;
 * - xpp_menu_stock_prepare(): once, in a menu mode, the extra rows of each enrolled choice
 *   (the like row's record with the labels at the list's declared words);
 * - xpp_menu_stock_apply(): setp_apply_row(S, extra key) calls the choice's apply() (which
 *   applies its like key through x70_settings_apply_stock) and is answered here.
 *   A forwarding binding records the extra choice and leaves its mapped key in the
 *   original native apply call.
 *   setp_apply_row(S, stock key) calls clear() while an extra key is remembered, then the
 *   stock routine applies the stock key;
 * - xpp_menu_stock_shown(): menu_shown_value and setp_effective_get of S answer the extra
 *   key while current() returns it, but only to a caller whose return address is one of
 *   `readers`, the stock code that draws S's rows, cursor and Q tile. Every other caller
 *   gets stock's answer, the stock key underneath, so no stock table is indexed by a key
 *   beyond the stock range. The callers asking while an extra key is current are recorded
 *   (xpp_menu_stock_callers) for the graph-board trace that names the readers;
 * - xpp_menu_stock_like(): availability (menucom_request) and dependency (SETPARAM) checks
 *   of an extra key ask stock about its like key;
 * - xpp_menu_stock_checkpoint(): at stock's checkpoint (bank_snapshot(0): menu open, each
 *   MENU/OK) the remembered key of each choice is recorded, and a change to or from an
 *   extra key requests the card save (x70_stock_choice_changed). DISP/BACK
 *   (bank_snapshot(1)) restores the recorded key: an extra key through apply() with stock
 *   writes suppressed (stock then copies the settings bank back itself), a stock key
 *   through clear();
 * - xpp_menu_stock_positions(): a setting stock keeps once for each position of the camera (the
 *   film of a group of mode dial positions). Its choice remembers its key at every position, and
 *   a stock row kept where the choice is not current leaves it (checkpoint_choice).
 * - xpp_menu_stock_reset(): stock reset the setting: clear(), the checkpoint with it, and the save.
 *
 * Stock writes: only x70_settings_apply_stock, with a stock key of S, from a choice's apply()
 * on a cursor move or MENU/OK: the bank write stock makes for that stock row. Nothing here
 * writes stock memory otherwise. */
#if defined(__arm__) && !defined(__SOFTFP__)
/* Data text (data_text_sources): no VFP or NEON, also where the build's flags vectorize. */
#pragma GCC target ("general-regs-only")
#endif
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_menu_stock_events.h"
#include "xpp_menu_stock.h"
#include "../resources/include/x70_mod_settings.h"

FM_EVENT_DEFINE(FM_StockChoiceApplied);

extern const struct xpp_menu_stock_rows __xpp_stock_rows_start[], __xpp_stock_rows_end[];
extern const struct xpp_stock_binding __xpp_stock_lists_start[], __xpp_stock_lists_end[];
extern const struct x70_persistent_stock_choice *x70_stock_choices[];
extern const struct x70_persistent_stock_choice *x70_stock_choice_of(unsigned int setting);
extern unsigned int x70_stock_choice_remembered(const struct x70_persistent_stock_choice *choice);
extern void x70_stock_choice_changed(unsigned int setting);
extern void xpp_menu_stock_restore_shown(unsigned int setting, unsigned int from, unsigned int to);
extern int xpp_settings_inits_done(void) __attribute__((weak));
extern volatile unsigned char ui_mode;
extern char menu_node[];        /* +0: the open table */

/* The engine's hook bodies (FM_HOOK_ENTRY_ARGS in lib/menu/xpp/menu_entries.c): stock code
 * past every hook. */
void setp_apply_row_hook_stock(void);
void setp_effective_get_hook_stock(void);
typedef unsigned int setp_apply_row_fn(unsigned int, unsigned int);
typedef unsigned int setp_effective_get_fn(unsigned int);

enum { MODE_REC = 3, MODE_PLAY = 4, MODE_SETUP_REC = 5, MODE_SETUP_PLAY = 6, RECORD_WORDS = 12, CALLERS = 16 };
extern const struct xpp_menu_stock_projection xpp_menu_stock_projection __attribute__((weak));
extern int xpp_menu_stock_transient_shown(unsigned int setting, unsigned int *key) __attribute__((weak));
extern void xpp_menu_stock_transient_like(unsigned int setting, unsigned int *key) __attribute__((weak));

static const struct xpp_menu_stock_projection *projection(unsigned int setting)
{
    const struct xpp_menu_stock_projection *policy = &xpp_menu_stock_projection;
    unsigned int mode = ui_mode;
    if (policy && policy->property == setting && (mode == MODE_REC || mode == MODE_SETUP_REC))
        return policy;
    return 0;
}

/* Return addresses of the stock calls that may see an extra key: the readers that draw a
 * served setting's rows, cursor and Q tile, as target symbols named from the graph-board
 * trace (xpp_menu_stock_callers, tests/test_stock_rows_graph.py). Each is a menu_shown_value
 * call whose caller only searches the open list's rows for the key, up to the end row:
 * - menu_row_info: the value a list page row shows (the I.Q. list column);
 * - the list cursor setup (unnamed in the ledger): the popup's cursor row and
 *   scroll position, a row index below the open list's row count.
 * Every other caller gets the stock key underneath. Never the call in setp_get_live64
 * (+0x8): it stands for every caller of that wrapper. Zero-terminated. */
extern char menu_row_info_shown_return[], menu_list_cursor_shown_return[];
static const char *const readers[] = { menu_row_info_shown_return, menu_list_cursor_shown_return, 0 };
/* A body's further readers, zero-terminated, from its own part of this library (the X-T3's
 * xt3-511/value_readers.c: the item value resolver behind the Q tile and the I.Q. row value). */
extern const unsigned int xpp_menu_stock_body_readers[] __attribute__((weak));

volatile unsigned int xpp_menu_stock_status;
/* Debug: lists built, extra rows added, choice applies, clears, checkpoint saves and
 * setp_apply_row calls with a key that is neither stock nor extra. */
volatile unsigned int xpp_menu_stock_counts[6];
/* Debug: refresh requests made to a binding (a choice change under an unchanged stock key). */
volatile unsigned int xpp_menu_stock_refreshes;
/* Debug: filtered layouts made after the build (xpp_menu_stock_relayout, checkpoints). */
volatile unsigned int xpp_menu_stock_relayouts;
/* Debug: the distinct return addresses that asked for a served setting's shown key while
 * an extra key was current, and bit i when caller i got the extra key. */
volatile unsigned int xpp_menu_stock_callers[CALLERS], xpp_menu_stock_callers_answered;
static unsigned int suppressed, ready;
/* Per declaration (index in the .xpp.stock_rows section): 1 + the extra rows shown, 0 for
 * all of them (xpp_menu_stock_show). */
static unsigned int shown_plus_one[XPP_STOCK_CHOICES];
/* Per declaration: bit l when its binding's list l was built (build() returned 1). */
static unsigned int built_lists[XPP_STOCK_CHOICES];
static unsigned int checkpoint_valid, checkpoint_key[XPP_STOCK_CHOICES];
/* Bit i of positioned: stock keeps a value of choice i's setting for each position of the camera
 * (xpp_menu_stock_positions). Bit i of checkpoint_away: at the last checkpoint such a choice remembered
 * a row of its own that was not current, so the position in use has a stock value of its own and the
 * choice belongs to another one. */
static unsigned int positioned, checkpoint_away;
/* Per declaration: the rows filter (xpp_menu_stock_filter), the shown key the lists were laid
 * out around, and bit i in relayout while declaration i's lists wait for a layout. */
static xpp_menu_stock_hidden_fn *filters[XPP_STOCK_CHOICES];
static unsigned int laid_key[XPP_STOCK_CHOICES], relayout;

static int menu_mode(void)
{
    unsigned int mode = ui_mode;
    return mode >= MODE_REC && mode <= MODE_SETUP_PLAY;
}

/* The XPP_MENU_STOCK_ROWS declaration for setting, or 0. */
const struct xpp_menu_stock_rows *xpp_menu_stock_rows_of(unsigned int setting)
{
    const struct xpp_menu_stock_rows *rows;
    if (!setting) return 0;
    for (rows = __xpp_stock_rows_start; rows < __xpp_stock_rows_end; ++rows)
        if (rows->binding->setting == setting || rows->binding->alternate_setting == setting)
            return rows;
    return 0;
}

static int stock_only(const struct xpp_stock_binding *binding)
{
    return binding->stock_only && binding->stock_only();
}

/* Stock names the primary property in the menu on either bank. */
static const struct x70_persistent_stock_choice *active_choice(unsigned int setting)
{
    const struct xpp_menu_stock_rows *rows = xpp_menu_stock_rows_of(setting);
    if (!rows) return 0;
    const struct xpp_stock_binding *binding = rows->binding;
    if (stock_only(binding)) return 0;
    if (setting == binding->setting && binding->use_alternate && binding->use_alternate())
        setting = binding->alternate_setting;
    return x70_stock_choice_of(setting);
}

static int extra(const struct x70_persistent_stock_choice *choice, unsigned int key)
{
    return key - choice->first_key < choice->key_count;
}

/* A logical checkpoint can carry a stable identity outside the picker range. */
static int remembered_extra(const struct x70_persistent_stock_choice *choice, unsigned int key)
{
    const struct xpp_stock_binding *binding;
    if (extra(choice, key)) return 1;
    if (!choice->remembered) return 0;
    binding = xpp_menu_stock_rows_of(choice->setting)->binding;
    return binding->encode_choice && binding->encode_choice(key);
}

static int stock_row(const struct xpp_stock_list *list, unsigned int key)
{
    unsigned int i;
    for (i = 0; i < list->stock_count; ++i)
        if (list->stock_rows[i].key == key) return (int)i;
    return -1;
}

/* key is a stock row of some list of binding (a Q list can hold keys the menu lists do
 * not, such as FILM SIMULATION's filter variants). */
static int stock_key(const struct xpp_stock_binding *binding, unsigned int key)
{
    unsigned int l;
    for (l = 0; l < binding->list_count; ++l)
        if (stock_row(&binding->lists[l], key) >= 0) return 1;
    return 0;
}

static unsigned int index_of(const struct xpp_menu_stock_rows *declared)
{
    return (unsigned int)(declared - __xpp_stock_rows_start);
}

static unsigned int shown_of(const struct xpp_menu_stock_rows *declared)
{
    unsigned int i = index_of(declared);
    return i < XPP_STOCK_CHOICES && shown_plus_one[i] ? shown_plus_one[i] - 1 : declared->key_count;
}

static xpp_menu_stock_hidden_fn *filter_of(const struct xpp_menu_stock_rows *declared)
{
    unsigned int i = index_of(declared);
    if (i < XPP_STOCK_CHOICES && filters[i]) return filters[i];
    return declared->hidden;
}

/* Extra key i's record: its like row's record with the labels at the list's words. */
static void extra_record(const struct xpp_menu_stock_rows *declared, const struct xpp_stock_list *list,
                         unsigned int i, struct xpp_stock_record *record)
{
    const struct xpp_menu_stock_label *label = &declared->labels[i];
    const struct xpp_menu_text *text = list->icon_word >= 0 && label->plain_text ? label->plain_text : label->text;
    *record = list->stock_records[stock_row(list, declared->likes[i])];
    if (text && list->text_word >= 0)
        record->word[list->text_word] = XPP_MENU_TEXT_WORD(*text);
    if (text && list->second_word >= 0)
        record->word[list->second_word] = XPP_MENU_TEXT_WORD(*(label->detail ? label->detail : text));
    if (label->icon && list->icon_word >= 0)
        record->word[list->icon_word] = label->icon;
    if (label->tile && list->tile_word >= 0)
        record->word[list->tile_word] = label->tile;
    if (label->badge && list->badge_word >= 0)
        record->word[list->badge_word] = label->badge;
}

/* The picker icon an extra row declares, also where the list's records have no word for it
 * (the film bracket lists); 0 for a stock key. */
unsigned int xpp_menu_stock_row_icon(unsigned int setting, unsigned int key)
{
    const struct xpp_menu_stock_rows *declared = xpp_menu_stock_rows_of(setting);
    if (!declared || key - declared->first_key >= declared->key_count) return 0;
    return declared->labels[key - declared->first_key].icon;
}

/* Row i of the full layout: the stock rows, then the extra keys. */
static unsigned int layout_key(const struct xpp_menu_stock_rows *declared, const struct xpp_stock_list *list,
                               unsigned int i)
{
    return i < list->stock_count ? list->stock_rows[i].key : declared->first_key + i - list->stock_count;
}

/* Row i of an "above like" layout: every extra key directly above the stock
 * row it stands on, in declaration order; extras whose like is no stock row
 * follow the stock rows. i stays below stock_count + shown. */
static unsigned int above_source(const struct xpp_menu_stock_rows *declared, const struct xpp_stock_list *list,
                                 unsigned int shown, unsigned int i)
{
    unsigned int n = list->stock_count, s, e, at = 0;
    for (s = 0; s < n; ++s) {
        for (e = 0; e < shown; ++e)
            if (stock_row(list, declared->likes[e]) == (int)s) {
                if (at++ == i) return n + e;
            }
        if (at++ == i) return s;
    }
    for (e = 0; e < shown; ++e) {
        if (stock_row(list, declared->likes[e]) >= 0) continue;
        if (at++ == i) return n + e;
    }
    return n + shown - 1u;
}

static unsigned int layout_source(const struct xpp_menu_stock_rows *declared,
                                  const struct xpp_stock_list *list,
                                  unsigned int shown, unsigned int insert,
                                  unsigned int position)
{
    if (list->order) return list->order[position];
    if (list->insert_above_like && shown) return above_source(declared, list, shown, position);
    if (position < insert) return position;
    if (position < insert + shown) return list->stock_count + position - insert;
    return position - shown;
}

/* Apply display order and filtering, then write from the end so the list stays
 * terminated while it changes. */
static void lay_out(const struct xpp_menu_stock_rows *declared, const struct xpp_stock_list *list,
                    unsigned int shown, xpp_menu_stock_hidden_fn *hidden, unsigned int current)
{
    unsigned int i, j = 0, n = list->stock_count, insert = n;
    unsigned int positions = n + (list->order ? list->capacity : shown);
    if (list->insert_after_like && shown == 1)
        insert = (unsigned int)stock_row(list, declared->likes[0]) + 1u;
    for (i = 0; i < positions; ++i) {
        unsigned int source = layout_source(declared, list, shown, insert, i);
        if (source < n + shown && (!hidden || !hidden(layout_key(declared, list, source), current))) ++j;
    }
    list->rows[j] = (struct xpp_stock_row){ XPP_STOCK_ROW_END, 0 };
    for (i = positions; i-- > 0;) {
        unsigned int source = layout_source(declared, list, shown, insert, i);
        unsigned int key;
        if (source >= n + shown) continue;
        key = layout_key(declared, list, source);
        if (hidden && hidden(key, current)) continue;
        --j;
        if (source < n) {
            list->records[j] = list->stock_records[source];
            list->rows[j] = list->stock_rows[source];
        } else {
            extra_record(declared, list, source - n, &list->records[j]);
            const void *child = list->extra_children && list->extra_children[source - n] ?
                list->extra_children[source - n] : list->extra_child;
            list->rows[j] = (struct xpp_stock_row){ key, (unsigned int)child };
        }
    }
}

void xpp_menu_stock_layout_transient(const struct xpp_menu_stock_rows *rows,
                                    unsigned int shown, xpp_menu_stock_hidden_fn *hidden,
                                    unsigned int current)
{
    const struct xpp_stock_list *list = rows->binding->lists;
    if (shown <= rows->key_count && shown <= list->capacity)
        lay_out(rows, list, shown, hidden, current);
}

static int word_ok(int w)
{
    return w >= -1 && w < RECORD_WORDS;
}

/* 1 when the list got the declaration's rows, 0 when it stays stock (a status bit says why). */
static int build(const struct xpp_menu_stock_rows *declared, const struct xpp_stock_list *list)
{
    unsigned int i, n = list->stock_count;
    for (i = 0; i < n; ++i)
        if (list->rows[i].key != list->stock_rows[i].key || list->rows[i].child != list->stock_rows[i].child) break;
    if (i < n || list->stock_rows[n].key != XPP_STOCK_ROW_END || list->rows[n].key != XPP_STOCK_ROW_END) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_MISMATCH;
        return 0;
    }
    for (i = 0; i < declared->key_count; ++i)
        if (stock_row(list, declared->likes[i]) < 0 || stock_row(list, declared->first_key + i) >= 0) {
            xpp_menu_stock_status |= XPP_MENU_STOCK_BAD_ROWS;
            return 0;
        }
    if (!word_ok(list->text_word) || !word_ok(list->second_word) || !word_ok(list->icon_word) ||
        !word_ok(list->tile_word) || !word_ok(list->badge_word)) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_BAD_ROWS;
        return 0;
    }
    if (declared->key_count > list->capacity) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_CAPACITY;
        return 0;
    }
    lay_out(declared, list, shown_of(declared), filter_of(declared), laid_key[index_of(declared)]);
    ++xpp_menu_stock_counts[0];
    xpp_menu_stock_counts[1] += declared->key_count;
    return 1;
}

/* The stock records of every binding's lists. The rows are static (restated stock rows). */
void xpp_menu_stock_copy(void)
{
    const struct xpp_stock_binding *binding;
    unsigned int l, i;
    for (binding = __xpp_stock_lists_start; binding < __xpp_stock_lists_end; ++binding)
        for (l = 0; l < binding->list_count; ++l)
            for (i = 0; i < binding->lists[l].stock_count; ++i)
                binding->lists[l].records[i] = binding->lists[l].stock_records[i];
}

/* The key setting shows: the choice's extra key while current() returns one, else the stock key. */
static unsigned int shown_key(unsigned int setting)
{
    const struct x70_persistent_stock_choice *choice = active_choice(setting);
    unsigned int key = choice ? choice->current(choice->context) : X70_MOD_VALUE_NONE;
    return choice && extra(choice, key) ? key : x70_settings_current_stock(setting);
}

/* The open table (menu_node +0) is a list of binding: one of its headers or a child table of
 * one of its rows (FILM SIMULATION's ACROS and MONOCHROME filters). The node keeps the last
 * table after a list closes, so this can answer 1 until another table opens. */
static int binding_open(const struct xpp_stock_binding *binding)
{
    unsigned int table = *(volatile unsigned int *)menu_node, l, i;
    for (l = 0; l < binding->list_count; ++l) {
        const struct xpp_stock_list *list = &binding->lists[l];
        for (i = 0; list->headers[i]; ++i)
            if ((unsigned int)list->headers[i] == table) return 1;
        for (i = 0; i < list->stock_count; ++i)
            if (list->stock_rows[i].child && list->stock_rows[i].child == table) return 1;
        if (list->extra_child && (unsigned int)list->extra_child == table) return 1;
        for (i = 0; list->extra_children && i < list->capacity; ++i)
            if (list->extra_children[i] && (unsigned int)list->extra_children[i] == table) return 1;
    }
    return 0;
}

/* Lay out declaration i's built lists around the key the setting shows now, unless a list of
 * its binding may be open or the camera is in no menu mode: then it waits (relayout). */
static int relay(const struct xpp_menu_stock_rows *declared)
{
    unsigned int i = index_of(declared), l;
    if (!ready) return 0;                   /* the build lays out with the filter */
    if (!menu_mode() || binding_open(declared->binding)) {
        relayout |= 1u << i;
        return 1;
    }
    relayout &= ~(1u << i);
    laid_key[i] = shown_key(declared->binding->setting);
    for (l = 0; l < declared->binding->list_count && l < 32; ++l)
        if (built_lists[i] & 1u << l)
            lay_out(declared, &declared->binding->lists[l], shown_of(declared), filter_of(declared), laid_key[i]);
    ++xpp_menu_stock_relayouts;
    return 0;
}

int xpp_menu_stock_filter(unsigned int setting, xpp_menu_stock_hidden_fn *hidden)
{
    const struct xpp_menu_stock_rows *declared = xpp_menu_stock_rows_of(setting);
    unsigned int i;
    if (!declared || (i = index_of(declared)) >= XPP_STOCK_CHOICES) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_SHOW_REFUSED;
        return -1;
    }
    filters[i] = hidden;
    relayout |= 1u << i;
    return 0;
}

int xpp_menu_stock_relayout(unsigned int setting)
{
    const struct xpp_menu_stock_rows *declared = xpp_menu_stock_rows_of(setting);
    if (!declared || index_of(declared) >= XPP_STOCK_CHOICES || !filters[index_of(declared)]) return -1;
    return relay(declared);
}

/* Lists of enrolled choices only: a declaration whose choice was refused stays stock.
 * Not before every X70_INIT has run: the choices enroll there (lib/xpp-settings' late start, on the
 * first ui_display_off_policy in a UI mode), but stock's first REC setp_effective_get (the shooting
 * screen's information) can come first. Built then, `ready` latched with nothing enrolled and the
 * lists stayed stock for good: no ULTRAFINE rows (camera test I; emulator: the late start 6M
 * instructions before the first prepare, and with the order reversed the popup shows 5 rows). */
void xpp_menu_stock_prepare(void)
{
    const struct xpp_menu_stock_rows *declared;
    unsigned int l;
    if (ready || !menu_mode()) return;
    if (xpp_settings_inits_done && !xpp_settings_inits_done()) return;
    ready = 1;
    for (declared = __xpp_stock_rows_start; declared < __xpp_stock_rows_end; ++declared) {
        if (xpp_menu_stock_rows_of(declared->binding->setting) != declared) {
            xpp_menu_stock_status |= XPP_MENU_STOCK_BAD_ROWS;     /* a second declaration */
            continue;
        }
        if (declared->key_count && !x70_stock_choice_of(declared->binding->setting)) continue;
        if (index_of(declared) < XPP_STOCK_CHOICES) {
            laid_key[index_of(declared)] = shown_key(declared->binding->setting);
            relayout &= ~(1u << index_of(declared));
        }
        for (l = 0; l < declared->binding->list_count; ++l)
            if (build(declared, &declared->binding->lists[l]) && index_of(declared) < XPP_STOCK_CHOICES &&
                l < 32)
                built_lists[index_of(declared)] |= 1u << l;
    }
}

int xpp_menu_stock_show(unsigned int setting, unsigned int shown)
{
    const struct xpp_menu_stock_rows *declared = xpp_menu_stock_rows_of(setting);
    unsigned int i, l, before;
    if (!declared || (i = index_of(declared)) >= XPP_STOCK_CHOICES || shown > declared->key_count ||
        (ready && ui_mode != MODE_REC)) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_SHOW_REFUSED;
        return -1;
    }
    before = shown_of(declared);
    shown_plus_one[i] = shown + 1;
    if (ready)
        for (l = 0; l < declared->binding->list_count && l < 32; ++l)
            if (built_lists[i] & 1u << l)
                lay_out(declared, &declared->binding->lists[l], shown, filter_of(declared), laid_key[i]);
    if (shown > before) xpp_menu_stock_restore_shown(setting, before, shown);
    return 0;
}

/* The enrolled choice of setting with its rows declared, or 0. */
static const struct x70_persistent_stock_choice *enrolled(unsigned int setting)
{
    const struct x70_persistent_stock_choice *choice;
    if (setting >= X70_MOD_SETTING_FIRST) return 0;
    choice = x70_stock_choice_of(setting);
    return choice && xpp_menu_stock_rows_of(setting) ? choice : 0;
}

/* The same, once its rows are built. */
static const struct x70_persistent_stock_choice *served(unsigned int setting)
{
    return ready && menu_mode() ? active_choice(setting) : 0;
}

/* The choice's remembered key moved from `before` while the stock key underneath did not
 * (the caller checked): stock sees no change and rebuilds nothing, so the rows' refresh
 * requests the rebuild. */
static void notify_changed(const struct x70_persistent_stock_choice *choice, unsigned int before)
{
    const struct xpp_menu_stock_rows *rows = xpp_menu_stock_rows_of(choice->setting);
    unsigned int key = x70_stock_choice_remembered(choice);
    if (key == before || !rows->refresh) return;
    rows->refresh(key);
    ++xpp_menu_stock_refreshes;
}

/* setp_apply_row(args[0] property, args[1] row key): 1 answers the call. */
static int apply_row(unsigned int *args, int commit)
{
    const struct x70_persistent_stock_choice *choice = served(args[0]);
    const struct xpp_menu_stock_projection *policy = projection(args[0]);
    if (policy) policy->native_key(&args[1]);
    if (commit && !suppressed) {
        const struct FM_StockChoiceApplied applied = { args[0], args[1] };
        FM_StockChoiceApplied_emit(&applied);
    }
    if (!choice) return 0;
    if (extra(choice, args[1])) {
        if (!choice->status || !choice->status(choice->context, args[1])) {
            const struct xpp_menu_stock_rows *rows = xpp_menu_stock_rows_of(args[0]);
            if (rows->binding->forward_apply) {
                choice->apply(choice->context, args[1]);
                ++xpp_menu_stock_counts[2];
                args[0] = rows->binding->setting;
                args[1] = rows->likes[args[1] - choice->first_key];
                return 0;
            }
            unsigned int before = x70_stock_choice_remembered(choice);
            unsigned int stock = x70_settings_current_stock(args[0]);
            choice->apply(choice->context, args[1]);
            ++xpp_menu_stock_counts[2];
            if (x70_settings_current_stock(args[0]) == stock) notify_changed(choice, before);
        }
        args[0] = 0;
        return 1;
    }
    if (remembered_extra(choice, x70_stock_choice_remembered(choice)) || extra(choice, choice->current(choice->context))) {
        unsigned int before = x70_stock_choice_remembered(choice);
        choice->clear(choice->context, args[1]);
        ++xpp_menu_stock_counts[3];
        /* The stock apply that follows rewrites the stock key it already holds. */
        if (args[1] == x70_settings_current_stock(args[0])) notify_changed(choice, before);
    } else if (xpp_menu_stock_rows_of(args[0])->binding->decode_choice) {
        /* A saved file identity can be pending with no current picker key. */
        choice->clear(choice->context, args[1]);
    }
    if (!stock_key(xpp_menu_stock_rows_of(args[0])->binding, args[1])) {
        ++xpp_menu_stock_counts[5];     /* a key in none of the setting's lists: stock decides */
        xpp_menu_stock_status |= XPP_MENU_STOCK_ODD_KEY;
    }
    return 0;
}

int xpp_menu_stock_apply(unsigned int *args) { return apply_row(args, 1); }
int xpp_menu_stock_preview(unsigned int *args) { return apply_row(args, 0); }

/* The rest of an apply that xpp_menu_stock_apply(args) forwarded, for a caller outside setp_apply_row's hook:
 * the stock body alone. Through the hook the stand-in key would read as the user picking that stock row, and
 * clear the choice just applied. */
void xpp_menu_stock_forwarded(unsigned int setting, unsigned int key)
{
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(setting, key);
}

/* Drawing-only Q artwork. Never return an added key to a native setting getter.
 * A like row's Q-role icon can stand for one current extra choice. Conflicting
 * mappings decline rather than choosing a registration order.
 */
unsigned int xpp_menu_stock_q_icon(unsigned int word)
{
    unsigned int i, l, found = 0;
    if (!ready) return 0;
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        const struct xpp_menu_stock_rows *rows;
        unsigned int current, extra_index, replacement;
        if (!choice || !(rows = xpp_menu_stock_rows_of(choice->setting))) continue;
        current = choice->current(choice->context);
        if (!extra(choice, current)) continue;
        extra_index = current - choice->first_key;
        if (extra_index >= shown_of(rows)) continue;
        replacement = rows->labels[extra_index].tile;
        if (!replacement || replacement == word) continue;
        for (l = 0; l < rows->binding->list_count; ++l) {
            const struct xpp_stock_list *list = &rows->binding->lists[l];
            int row;
            if (list->tile_word < 0 || list->tile_word >= 12) continue;
            row = stock_row(list, rows->likes[extra_index]);
            if (row < 0 || list->stock_records[row].word[list->tile_word] != word) continue;
            if (found && found != replacement) return 0;
            found = replacement;
        }
    }
    return found;
}

static int reader(unsigned int caller)
{
    unsigned int i;
    for (i = 0; readers[i]; ++i)
        if ((unsigned int)readers[i] == caller) return 1;
    if (xpp_menu_stock_body_readers)
        for (i = 0; xpp_menu_stock_body_readers[i]; ++i)
            if (xpp_menu_stock_body_readers[i] == caller) return 1;
    return 0;
}

/* Record caller (bit `answered`), once per distinct caller. */
static void trace(unsigned int caller, int answered)
{
    unsigned int i;
    for (i = 0; i < CALLERS && xpp_menu_stock_callers[i] && xpp_menu_stock_callers[i] != caller; ++i) {}
    if (i == CALLERS) return;
    xpp_menu_stock_callers[i] = caller;
    if (answered) xpp_menu_stock_callers_answered |= 1u << i;
}

/* The extra key shown by a menu consumer that looks up values in the extended rows. */
int xpp_menu_stock_effective_key(unsigned int setting, unsigned int *key)
{
    const struct xpp_menu_stock_projection *policy = projection(setting);
    const struct x70_persistent_stock_choice *choice;
    unsigned int current;
    if (policy) return policy->shown(key);
    choice = served(setting);
    if (!choice) return 0;
    current = choice->current(choice->context);
    if (!extra(choice, current)) return 0;
    *key = current;
    return 1;
}

/* The row key setting shows (menu_shown_value, setp_effective_get) to the stock caller
 * returning to `caller`: the extra key for a declared reader, else stock's answer. */
int xpp_menu_stock_shown(unsigned int setting, unsigned int *key, unsigned int caller)
{
    const struct x70_persistent_stock_choice *choice = served(setting);
    const struct xpp_menu_stock_projection *policy = projection(setting);
    unsigned int current;
    int answer;
    if (ui_mode == MODE_PLAY && xpp_menu_stock_transient_shown &&
        reader(caller) && xpp_menu_stock_transient_shown(setting, key))
        return 1;
    if (policy && reader(caller)) return policy->shown(key);
    if (!choice) return 0;
    current = choice->current(choice->context);
    if (!extra(choice, current)) return 0;
    answer = reader(caller);
    trace(caller, answer);
    if (answer) *key = current;
    return answer;
}

/* An extra key in an availability or dependency check becomes its like key. */
void xpp_menu_stock_like(unsigned int setting, unsigned int *key)
{
    const struct x70_persistent_stock_choice *choice = served(setting);
    const struct xpp_menu_stock_projection *policy = projection(setting);
    if (policy) policy->native_key(key);
    if (ui_mode == MODE_PLAY && xpp_menu_stock_transient_like)
        xpp_menu_stock_transient_like(setting, key);
    if (choice && extra(choice, *key))
        *key = xpp_menu_stock_rows_of(setting)->likes[*key - choice->first_key];
}

/* 1 and the extra key `*key` while setting's choice holds one, for a caller that reads the
 * shown key itself rather than through a stock reader (a Focal page). */
int xpp_menu_stock_extra(unsigned int setting, unsigned int *key)
{
    const struct x70_persistent_stock_choice *choice = served(setting);
    unsigned int current;
    if (!choice) return 0;
    current = choice->current(choice->context);
    if (!extra(choice, current)) return 0;
    *key = current;
    return 1;
}

/* Choice i's remembered key becomes its checkpoint; a change to or from an extra key since the
 * last one requests the card save.
 *
 * A choice that was away at the last checkpoint (checkpoint_away) is put back first when what is kept
 * here is a stock row: the rows applied since were this position's own setting (a live picker applies
 * every row its focus passes, and a stock row clears the choice), and stock leaves the setting of the
 * other positions alone. Its apply() runs with stock writes suppressed, as at the start restore. An
 * extra row kept here is a new choice and stays. Without xpp_menu_stock_positions no choice is ever
 * away. */
static void checkpoint_choice(const struct x70_persistent_stock_choice *choice, unsigned int i)
{
    unsigned int key;
    if (checkpoint_away >> i & 1u && !extra(choice, choice->current(choice->context))) {
        ++suppressed;
        choice->apply(choice->context, checkpoint_key[i]);
        --suppressed;
    }
    key = x70_stock_choice_remembered(choice);
    if (checkpoint_valid && key != checkpoint_key[i] &&
        (remembered_extra(choice, key) || remembered_extra(choice, checkpoint_key[i]))) {
        x70_stock_choice_changed(choice->setting);
        ++xpp_menu_stock_counts[4];
    }
    checkpoint_key[i] = key;
    checkpoint_away &= ~(1u << i);
    if (positioned >> i & 1u && extra(choice, key) && !extra(choice, choice->current(choice->context)))
        checkpoint_away |= 1u << i;
}

void xpp_menu_stock_positions(unsigned int setting)
{
    unsigned int i;
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (x70_stock_choices[i] && x70_stock_choices[i]->setting == setting) positioned |= 1u << i;
}

/* 1 when choice i takes part in a checkpoint. */
static int checkpointed(const struct x70_persistent_stock_choice *choice)
{
    if (!choice || !ready || !enrolled(choice->setting)) return 0;
    /* Stock's temporary edit bank is outside this choice's checkpoint. */
    return !stock_only(xpp_menu_stock_rows_of(choice->setting)->binding);
}

/* A checkpoint for a page that applies choices outside stock's menu (a Focal page: stock runs no
 * bank_snapshot for it): when the page opens, and whenever it keeps what it applied (a picker
 * closed, the page closed). The first call only records the keys; a later one requests the card
 * save of each choice whose remembered key moved to or from an extra key since the checkpoint
 * before, stock's or the page's. A focus move of a live picker is no checkpoint, so it saves
 * nothing. The lists are not laid out again here. */
void xpp_menu_stock_kept(void)
{
    unsigned int i;
    if (!ready) return;     /* no choice is served yet, so the page applied none */
    for (i = 0; i < XPP_STOCK_CHOICES; ++i)
        if (checkpointed(x70_stock_choices[i])) checkpoint_choice(x70_stock_choices[i], i);
    checkpoint_valid = 1;
}

/* bank_snapshot(restore): 0 is stock's checkpoint, 1 its DISP/BACK restore. */
void xpp_menu_stock_checkpoint(unsigned int restore)
{
    unsigned int i, key;
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        if (!checkpointed(choice)) continue;
        if (restore == 0) {
            checkpoint_choice(choice, i);
        } else if (restore == 1 && checkpoint_valid) {
            unsigned int before = x70_stock_choice_remembered(choice);
            key = checkpoint_key[i];
            if (remembered_extra(choice, key)) {
                ++suppressed;
                choice->apply(choice->context, key);
                --suppressed;
            } else if (remembered_extra(choice, before)) {
                choice->clear(choice->context, key);
            }
            /* Stock copies the bank back after this hook: a bank that held the stock key
             * all along leaves stock without a change to rebuild for. */
            notify_changed(choice, before);
        }
    }
    if (restore == 0) {
        const struct xpp_menu_stock_rows *declared;
        checkpoint_valid = 1;
        /* A filtered list keeps the shown key's row: lay it out again once the shown key
         * moved, or when a layout waits, if no list of the binding is open. A declaration that
         * only hides rows (XPP_MENU_STOCK_FILTER_ONLY) has no choice, and its lists too. */
        for (declared = __xpp_stock_rows_start; declared < __xpp_stock_rows_end; ++declared) {
            i = index_of(declared);
            if (i < XPP_STOCK_CHOICES && filters[i] && ready && menu_mode() && !stock_only(declared->binding) &&
                (relayout & 1u << i || shown_key(declared->binding->setting) != laid_key[i]))
                relay(declared);
        }
    }
}

/* The checkpoint goes too: with the choice away (checkpoint_away) the next one would put it back. The card is told also
 * when no extra row was in use: one that is hidden (a movie film under HIDE FEATURES) is still saved there. */
void xpp_menu_stock_reset(unsigned int setting)
{
    unsigned int i, before;
    for (i = 0; i < XPP_STOCK_CHOICES; ++i) {
        const struct x70_persistent_stock_choice *choice = x70_stock_choices[i];
        if (!choice || choice->setting != setting) continue;
        before = x70_stock_choice_remembered(choice);
        choice->clear(choice->context, X70_MOD_VALUE_NONE);
        checkpoint_key[i] = x70_stock_choice_remembered(choice);
        checkpoint_away &= ~(1u << i);
        x70_stock_choice_changed(setting);
        notify_changed(choice, before);
    }
}

int xpp_menu_stock_restoring(void)
{
    return suppressed != 0;
}

/* Boot restore (stock_choices.c): a choice's apply() writes no stock setting meanwhile. */
void xpp_menu_stock_suppress(int begin)
{
    if (begin) ++suppressed;
    else if (suppressed) --suppressed;
}

/* Before the rows are built too: a Fn action or capture code in REC may call it. */
void x70_settings_apply_stock(unsigned int setting, unsigned int key)
{
    const struct x70_persistent_stock_choice *choice = enrolled(setting);
    const struct xpp_stock_binding *binding;
    unsigned int l;
    if (suppressed) return;
    if (!choice || extra(choice, key) || !menu_mode()) {
        xpp_menu_stock_status |= XPP_MENU_STOCK_REFUSED;
        return;
    }
    binding = xpp_menu_stock_rows_of(setting)->binding;
    for (l = 0; l < binding->list_count; ++l)
        if (stock_row(&binding->lists[l], key) < 0) {
            xpp_menu_stock_status |= XPP_MENU_STOCK_REFUSED;
            return;
        }
    FM_ENTRY_ARGS_STOCK(setp_apply_row_hook, setp_apply_row_fn)(setting, key);
}

unsigned int x70_settings_current_stock(unsigned int setting)
{
    return FM_ENTRY_ARGS_STOCK(setp_effective_get_hook, setp_effective_get_fn)(setting);
}
