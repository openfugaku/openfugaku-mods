/* Stock's setting and command rows as actions: see
 * include/fm_stock_menu_tree.h.
 *
 * A choice is taken as stock's own menu takes it: by stock's numbers, the
 * setting of the page of choices and the choice's key
 * (fm_stock_settings_native.h). For a choice that stands for a page of its
 * own (FILM SIMULATION's ACROS) that is the inner page's setting and the
 * inner choice's key.
 *
 * The call leaves three things to its caller, and they are kept here so
 * that a presenter needs to know none of them:
 *
 * - a row stock dims is not changed, nor a choice stock dims;
 * - a row of a menu that is not the camera's mode's (a movie menu row while
 *   the camera takes stills: changing one left stock waiting for good) is
 *   not changed;
 * - stock works on a change over its next UI messages: the outcome is asked
 *   when one of stock's own arrives (FM_StockMenuTree_serve), never in a
 *   loop of posted work.
 *
 * A setting the body does not change this way (not on its list of plain
 * settings, a row of another mode's menu) still opens its choices, every
 * one shown as one that cannot be chosen now: a read-only list. Rows the
 * tree cannot run at all, commands and screens stock draws itself, read
 * as disabled. */
#include <stdint.h>
#include "fm_menu_events.h"
#include "fm_stock_menu.h"
#include "fm_stock_menu_mode.h"
#include "fm_stock_menu_status.h"
#include "fm_stock_menu_tree.h"
#include "fm_stock_settings_native.h"
#include "tree.h"

/* One option: its catalog row, its key as the action reads it, whether
 * stock allows it now, and the setting and key stock takes it by. */
struct option {
    struct FM_StockMenuItem item;
    uint32_t key;
    int allowed;
    FM_StockSetting setting;
    unsigned int stock_key;
};

/* The change handed to stock last, while stock may still work on it. */
static struct {
    unsigned int token;
    FM_ActionId id;
} pending;
static unsigned int served;

/* The setting of a page of choices: the page's own, else the row's. */
static FM_StockSetting list_setting(const struct FM_StockMenuItem *row)
{
    FM_StockSetting setting = 0;
    return FM_StockMenu_pageSetting(row->child, &setting) == 1 && setting ? setting : row->setting;
}

/* One option of the walk below: option `seen` is `found`; it goes to
 * `list` while there is room, and to `out` when it is option `index`. */
static void take(const struct option *found, int seen, int index, struct option *out, struct option *list,
                 int room)
{
    if (list && seen < room) list[seen] = *found;
    if (out && seen == index) *out = *found;
}

/* Walk the options of the page of choices that setting row `row` opens.
 * Returns their number. `out` (when not null) takes option `index`; `list`
 * (when not null) takes the first `room` options. Each choice read is a status read
 * of stock's: through stock's row reader that is stock's availability test,
 * which for some settings works out each choice's file size (IMAGE SIZE). */
static int walk(const struct FM_StockMenuItem *row, int index, struct option *out, struct option *list, int room)
{
    struct FM_StockMenuItem choice, inner;
    const FM_StockSetting setting = list_setting(row);
    unsigned int at, inner_at;
    int seen = 0;
    ++FM_StockMenuTree_state.walks;
    for (at = 0; FM_StockMenu_row(row->child, at, &choice) == 1; ++at) {
        if (FM_StockMenuTree_status(&choice) == FM_MenuStatus_HIDDEN) continue;
        if (!FM_StockMenuTree_isGroup(&choice)) {
            const struct option found = {choice, choice.key, choice.status != 2, setting, choice.key};
            take(&found, seen++, index, out, list, room);
            continue;
        }
        for (inner_at = 0; FM_StockMenu_row(choice.child, inner_at, &inner) == 1; ++inner_at) {
            if (FM_StockMenuTree_status(&inner) == FM_MenuStatus_HIDDEN) continue;
            {
                const struct option found = {inner, FM_STOCK_MENU_TREE_NESTED_KEY(choice.key, inner.key),
                                             choice.status != 2 && inner.status != 2, list_setting(&choice),
                                             inner.key};
                take(&found, seen++, index, out, list, room);
            }
        }
    }
    return seen;
}

/* The options are read once and kept until stock may answer otherwise.
 * A list is read many times while it is shown: its number at every read
 * of its row, an option at each layout of each of its cells, all of them
 * again to find the one in use. Read afresh each time, IMAGE SIZE's 15
 * choices cost about 500 status reads per layout, and its list took 5 to
 * 10 s to open on the camera. What stock answers changes when a setting
 * changes: a change handed to stock, stock's own messages
 * (FM_StockMenuTree_serve), an opening, a state of the body
 * (FM_StockMenuTree_forget). Each starts a new generation, and nothing kept
 * from an older one is used. The camera's mode and whether the body
 * changes a setting this way are asked at each read, as before. */
enum { KEPT_LISTS = 1, KEPT_OPTIONS = 40, KEPT_COUNTS = 16 };
static unsigned int generation = 1;
static struct {
    FM_ActionId id;
    unsigned int generation;
    int count;
    int current_read;      /* `current` holds the option in use */
    uint32_t current;
    struct option options[KEPT_OPTIONS];
} kept[KEPT_LISTS];
static struct {
    FM_ActionId id;
    unsigned int generation;
    int count;
} counts[KEPT_COUNTS];
static unsigned int kept_next, counts_next;

/* The statuses the catalog keeps (fm_stock_menu_status.h) are of the same
 * generations: a page's rows are read several times for one layout, and
 * again at every key. */
void FM_StockMenuTree_forget(void)
{
    static int keeping;
    if (!++generation) generation = 1;
    if (!keeping && FM_StockMenu_statusKeep) {
        FM_StockMenu_statusKeep();
        keeping = 1;
    }
    if (FM_StockMenu_statusNext) FM_StockMenu_statusNext();
}

/* The options of setting row `item`: their number; `out` (when not null)
 * takes option `index` when there is one. A list whose options are asked
 * for (the one shown) is kept whole; of other rows only the number. */
static int options(const struct FM_StockMenuItem *item, int index, struct option *out)
{
    unsigned int at;
    int count;
    for (at = 0; at < KEPT_LISTS; ++at)
        if (kept[at].generation == generation && kept[at].id == item->id) {
            if (out && index >= 0 && index < kept[at].count) *out = kept[at].options[index];
            return kept[at].count;
        }
    if (!out) {
        for (at = 0; at < KEPT_COUNTS; ++at)
            if (counts[at].generation == generation && counts[at].id == item->id) return counts[at].count;
        at = counts_next++ % KEPT_COUNTS;
        counts[at].count = walk(item, -1, 0, 0, 0);
        counts[at].id = item->id;
        counts[at].generation = generation;
        return counts[at].count;
    }
    at = kept_next++ % KEPT_LISTS;
    count = walk(item, -1, 0, kept[at].options, KEPT_OPTIONS);
    if (count > KEPT_OPTIONS) {
        /* Too long to keep: this option alone, read again. */
        kept[at].generation = 0;
        if (index >= 0 && index < count) walk(item, index, out, 0, 0);
        return count;
    }
    kept[at].id = item->id;
    kept[at].count = count;
    kept[at].current_read = 0;
    kept[at].generation = generation;
    if (index >= 0 && index < count) *out = kept[at].options[index];
    return count;
}

/* The key of the option stock shows for setting row `item`, or
 * FM_ACTION_NONE. */
static uint32_t read_current(const struct FM_StockMenuItem *item)
{
    struct FM_StockMenuItem choice;
    FM_StockMenuRow chosen = 0;
    unsigned int key = 0, inner = 0, group = 0;
    if (FM_StockMenu_rowChoice(item->id, &key) != 1) return FM_ACTION_NONE;
    /* Stock answers an inner choice's key for the outer setting while that
     * choice is in use. */
    if (FM_StockMenu_rowByKey(item->child, key, &chosen) != 1)
        return FM_StockMenuTree_innerByKey(item->child, key, &chosen, &group) ?
            FM_STOCK_MENU_TREE_NESTED_KEY(group, key) : FM_ACTION_NONE;
    if (FM_StockMenu_find(chosen, &choice) != 1) return FM_ACTION_NONE;
    if (!FM_StockMenuTree_isGroup(&choice)) return key;
    return FM_StockMenu_rowChoice(chosen, &inner) == 1 ? FM_STOCK_MENU_TREE_NESTED_KEY(key, inner) : FM_ACTION_NONE;
}

/* The same, kept with the row's options while they are kept: every cell
 * of the list shown asks for it. */
static uint32_t current(const struct FM_StockMenuItem *item)
{
    unsigned int at;
    for (at = 0; at < KEPT_LISTS; ++at)
        if (kept[at].generation == generation && kept[at].id == item->id) {
            if (!kept[at].current_read) {
                kept[at].current = read_current(item);
                kept[at].current_read = 1;
            }
            return kept[at].current;
        }
    return read_current(item);
}

/* Nonzero when row `item` is in the menu of the camera's mode: its page's
 * top page is that menu's. */
static int in_mode(const struct FM_StockMenuItem *item)
{
    enum FM_StockMenuRoot mode;
    FM_StockMenuPage page = 0, top = 0, parent = 0;
    unsigned int at, depth;
    if (FM_StockMenu_modeRoot(&mode) != 1 || FM_StockMenu_root(mode, &top) != 1 ||
        FM_StockMenu_rowPage(item->id, &page, &at) != 1)
        return 0;
    for (depth = 0; depth < 16 && FM_StockMenu_parent(page, &parent, &at) == 1; ++depth) page = parent;
    return page == top;
}

/* Rows the tree can do something with: a setting with a page of choices.
 * Commands and screens stock draws itself are stock's alone. */
static int runs(const struct FM_StockMenuItem *item)
{
    return item->kind == FM_STOCK_MENU_SETTING && item->child;
}

/* What the option list shows: stock's own allowance, and whether the
 * change can be made here: the row undimmed, in the menu of the camera's
 * mode, and its setting one the body changes this way. */
static int may_take(const struct FM_StockMenuItem *item, const struct option *option)
{
    return option->allowed && FM_StockMenuTree_status(item) == FM_MenuStatus_ENABLED && in_mode(item) &&
        FM_StockSettingsNative_changes(option->setting) == 1;
}

static enum FM_Result get(void *self, FM_ActionId id, struct FM_Action *out)
{
    static char description[TEXT_BYTES];
    struct FM_StockMenuItem item;
    FM_StockResource help = 0;
    (void)self;
    if (!FM_StockMenuTree_row(id, &item) || item.kind == FM_STOCK_MENU_PAGE) return FM_Result_REJECTED;
    *out = (struct FM_Action){.current = FM_ACTION_NONE};
    out->enabled = runs(&item) && FM_StockMenuTree_status(&item) == FM_MenuStatus_ENABLED;
    FM_StockMenuTree_setName(&out->label, &item, 0);
    /* Stock's help text for the row, where it keeps one. */
    if (FM_StockMenu_rowHelp(item.id, &help) == 1 && FM_StockMenuTree_text(help, description, sizeof description, 0)) {
        out->description.resource = help;
        out->description.utf8 = description;
    }
    if (item.kind != FM_STOCK_MENU_SETTING) {
        out->kind = FM_ActionKind_COMMAND;
        return FM_Result_DONE;
    }
    out->kind = FM_ActionKind_CHOICE;
    if (item.child) {
        out->count = options(&item, -1, 0);
        out->current = current(&item);
    }
    /* Stock still works on the change of this row. */
    out->busy = pending.token && pending.id == id &&
        FM_StockSettingsNative_outcome(pending.token) == FM_STOCK_SETTINGS_NATIVE_PENDING;
    return FM_Result_DONE;
}

static enum FM_Result get_option(void *self, FM_ActionId id, int index, struct FM_ActionOption *out)
{
    static char description[TEXT_BYTES];
    struct FM_StockMenuItem item;
    struct option option;
    FM_StockResource text = 0, artwork = 0, help = 0;
    (void)self;
    if (!FM_StockMenuTree_row(id, &item) || !runs(&item) || index < 0 || index >= options(&item, index, &option))
        return FM_Result_REJECTED;
    ++FM_StockMenuTree_state.options;
    *out = (struct FM_ActionOption){.key = option.key, .allowed = may_take(&item, &option) != 0};
    FM_StockMenuTree_setName(&out->caption, &option.item, 0);
    if (FM_StockMenu_rowValue(option.item.id, &text, &artwork) == 1 && artwork) {
        out->artwork.kind = FM_IconKind_ARTWORK;
        out->artwork.value = artwork;
    }
    if (FM_StockMenu_rowHelp(option.item.id, &help) == 1 &&
        FM_StockMenuTree_text(help, description, sizeof description, 0)) {
        out->description.resource = help;
        out->description.utf8 = description;
    }
    return FM_Result_DONE;
}

static enum FM_Result preview(void *self, FM_ActionId id, uint32_t key)
{
    struct FM_StockMenuItem item;
    (void)self;
    return key == FM_ACTION_NONE && FM_StockMenuTree_row(id, &item) && item.kind != FM_STOCK_MENU_PAGE ?
        FM_Result_DONE : FM_Result_REJECTED;
}

/* The option of setting row `item` whose key is `key`. */
static int option_of(const struct FM_StockMenuItem *item, uint32_t key, struct option *out)
{
    int index, count = options(item, -1, 0);
    for (index = 0; index < count; ++index)
        if (options(item, index, out) > index && out->key == key) return 1;
    return 0;
}

static enum FM_Result refuse(uint32_t *counter)
{
    ++*counter;
    return FM_Result_REJECTED;
}

/* Takes choice `key` of setting row `id`: accepted (DONE) once stock has
 * the change, or when stock already shows the choice. Rejected when the
 * row, the choice or the setting is not one to change now, or stock is
 * busy: the action then reads busy while the earlier change runs, the
 * list stays open and OK can be pressed again. */
static enum FM_Result apply(void *self, FM_ActionId id, uint32_t key)
{
    struct FM_StockMenuTreeState *state = &FM_StockMenuTree_state;
    struct FM_StockMenuItem item;
    struct option option;
    unsigned int token = 0;
    int answer;
    (void)self;
    /* The row's status is asked of stock now, not taken from what the
     * catalog kept for the layouts. */
    if (FM_StockMenu_statusNext) FM_StockMenu_statusNext();
    if (!FM_StockMenuTree_row(id, &item) || !runs(&item)) return refuse(&state->apply_kind);
    if (FM_StockMenuTree_status(&item) != FM_MenuStatus_ENABLED) return refuse(&state->apply_dimmed);
    if (!option_of(&item, key, &option)) return refuse(&state->apply_kind);
    if (!option.allowed) return refuse(&state->apply_dimmed);
    if (!in_mode(&item)) return refuse(&state->apply_mode);
    if (FM_StockSettingsNative_changes(option.setting) != 1) return refuse(&state->apply_kind);
    if (key == current(&item)) return FM_Result_DONE;
    answer = FM_StockSettingsNative_apply(option.setting, option.stock_key, &token);
    if (answer == FM_STOCK_SETTINGS_NATIVE_BUSY) return refuse(&state->apply_busy);
    if (answer != FM_STOCK_SETTINGS_NATIVE_ACCEPTED) return refuse(&state->apply_refused);
    pending.token = token;
    pending.id = id;
    ++state->applied;
    FM_StockMenuTree_forget();
    /* Stock's setter has stored the value by now: rows read it again. */
    FM_MenuChanged_emit();
    return FM_Result_DONE;
}

static bool is_enabled(void *self, FM_ActionId id)
{
    struct FM_StockMenuItem item;
    (void)self;
    return FM_StockMenuTree_row(id, &item) && runs(&item) && FM_StockMenuTree_status(&item) == FM_MenuStatus_ENABLED;
}

static const struct FM_ActionProvider provider = {
    .get = get,
    .getOption = get_option,
    .preview = preview,
    .apply = apply,
    .isEnabled = is_enabled,
};

const struct FM_ActionProvider *FM_StockMenuTree_actions(void)
{
    return &provider;
}

int FM_StockMenuTree_changing(void)
{
    return pending.token &&
        FM_StockSettingsNative_outcome(pending.token) == FM_STOCK_SETTINGS_NATIVE_PENDING;
}

void FM_StockMenuTree_serve(int opening)
{
    struct FM_StockMenuTreeState *state = &FM_StockMenuTree_state;
    const unsigned int revision = FM_StockSettingsNative_revision();
    if (pending.token) {
        const int outcome = FM_StockSettingsNative_outcome(pending.token);
        if (outcome != FM_STOCK_SETTINGS_NATIVE_PENDING) {
            if (outcome == FM_STOCK_SETTINGS_NATIVE_COMMITTED) ++state->committed;
            else ++state->failed;
            pending.token = 0;
        }
    }
    if (opening) {
        /* Stock's own changes (a dial, stock's menu) advance no revision:
         * the rows are read again whenever the menu opens. */
        served = revision;
        ++state->openings;
        FM_StockMenuTree_forget();
        FM_Menu_advanceRevision();
        return;
    }
    if (revision == served) return;
    served = revision;
    ++state->decided;
    FM_StockMenuTree_forget();
    FM_MenuChanged_emit();
}
