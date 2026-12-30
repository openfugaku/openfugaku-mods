#include "api.h"
#include "x70mod.h"
#include "fm_late_hooks.h"
#include "x70_lifetime.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_menu_nodes.h"
#include "menu_xp5_registry_choices_target.generated.h"

enum {
    CHOICE_EXTENSIONS = 4,
    SELECTION_EVENT = 0x31,     /* a list publishes its selected row's setting and key */
};
static const struct FM_MenuStockChoiceExtension *extensions[CHOICE_EXTENSIONS];
static unsigned int extension_count;
static FM_MenuStockValueMap value_map_extension;
static FM_MenuStockApply apply_extension;

static int restore_extension(void *context)
{
    ((const struct FM_MenuStockChoiceExtension *)context)->restore();
    return 0;
}

bool FM_MenuStock_extendChoices(const struct FM_MenuStockChoiceExtension *record)
{
    unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
    if (!record || count >= CHOICE_EXTENSIONS)
        return false;
    for (unsigned int i = 0; i < count; ++i)
        if (extensions[i] == record)
            return true;
    /* Held before the extension is asked anything, so TEARDOWN undoes whatever it then writes. */
    if (record->restore && x70_lifetime_hold(restore_extension, (void *)(uintptr_t)record) <= 0)
        return false;
    extensions[count] = record;
    __atomic_store_n(&extension_count, count + 1, __ATOMIC_RELEASE);
    return true;
}

static const struct fm_menu_shadow_choice *external_choice_ext(const struct fm_menu_node *active,
                                                                bool *shadow_setting)
{
    unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
    for (unsigned int i = 0; i < count; ++i) {
        const struct fm_menu_shadow_choice *found =
            extensions[i]->choice ? extensions[i]->choice(active) : 0;
        if (found) {
            if (shadow_setting)
                *shadow_setting = extensions[i]->shadow_setting;
            return found;
        }
    }
    if (shadow_setting)
        *shadow_setting = false;
    return 0;
}

bool FM_MenuStock_extendValueMap(FM_MenuStockValueMap map)
{
    FM_MenuStockValueMap none = 0;
    return map && __atomic_compare_exchange_n(&value_map_extension, &none, map, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

bool FM_MenuStock_extendApply(FM_MenuStockApply apply)
{
    FM_MenuStockApply none = 0;
    return apply && __atomic_compare_exchange_n(&apply_extension, &none, apply, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

static const struct fm_menu_shadow_choice *external_choice(const struct fm_menu_node *active)
{
    return external_choice_ext(active, 0);
}

static inline bool in_rows(const struct fm_menu_node_entry *entry, const struct fm_menu_node *active)
{
    return FM_MenuStock_isChoiceRow(entry->choices, entry->choice_count, active);
}

/* The choice-editor rows live in the node table entry that owns the cursor
 * (the first entry when it is elsewhere). This generalizes the earlier `list`,
 * `choices` and `choice_count` singletons; with one page every lookup answers
 * as before.
 *
 * Stock asks for a setting many thousand times while a menu page is read
 * (the overrides below sit on its getters), almost always with the cursor
 * elsewhere: the lookup costs a few compares per entry, not one per row. */
__attribute__((noinline))
static struct fm_menu_node_entry *entry_for(const struct fm_menu_node *active)
{
    struct fm_menu_nodes *ns = FM_MenuStock_nodes();
    for (unsigned int i = 0; i < ns->count; ++i) {
        struct fm_menu_node_entry *entry = &ns->entries[i];
        if (active == entry->page || (entry->list && active == entry->list))
            return entry;
        if (in_rows(entry, active))
            return entry;
    }
    /* The cursor is elsewhere: the first page answers, as the single page did. */
    return ns->count ? &ns->entries[0] : 0;
}

int FM_MenuStock_choiceSetting(unsigned int index)
{
    static const int settings[] = {
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_1,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_2,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_3,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_4,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_5,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_6,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_7,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_8,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_9,
        MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_10,
    };
    return index < sizeof settings / sizeof settings[0] ? settings[index] : -1;
}

const struct fm_menu_node *FM_MenuStock_choiceLayout(void)
{
    return FM_MenuStock_lookup(MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_TEMPLATE);
}

void FM_MenuStock_fitChoice(struct fm_menu_shadow_choice *choice)
{
#ifdef MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_HELP_ROWS
    /* Stock draws this kind of page with a help area and fewer rows. A longer
     * list turns the page after that many, as stock's own do. */
    if (choice->count > MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_HELP_ROWS)
        choice->node.rows_per_page = MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_HELP_ROWS;
#else
    (void)choice;
#endif
}

void FM_MenuStock_setChoices(struct fm_menu_node *node,
                             struct fm_menu_shadow_choice *rows, unsigned int count)
{
    struct fm_menu_nodes *ns = FM_MenuStock_nodes();
    struct fm_menu_node_entry *entry = fm_menu_nodes_find_owned(ns, node->parent);
    if (!entry)
        entry = ns->count ? &ns->entries[0] : 0;
    if (!entry)
        return;
    /* A page's second list is an entry of its own that shares the page: the
     * cursor's lookups find the entry whose list or rows hold it. */
    if (entry->list && entry->list != node) {
        if (fm_menu_nodes_add(ns, entry->stock, entry->page))
            return;
        entry = &ns->entries[ns->count - 1];
    }
    entry->list = node;
    entry->view = 0;
    entry->choices = rows;
    entry->choice_count = count;
}

/* Stock looks for the value of a row by its setting, row by row and into the
 * lists the rows open: a list that opens others would show the values of their
 * rows. `view` is the list without what its rows open, for those reads alone;
 * the cursor keeps the list. */
void FM_MenuStock_setListView(const struct fm_menu_node *list, struct fm_menu_node *view)
{
    struct fm_menu_nodes *ns = FM_MenuStock_nodes();
    for (unsigned int i = 0; i < ns->count; ++i)
        if (ns->entries[i].list == list)
            ns->entries[i].view = view;
}

static struct fm_menu_node *read_list(const struct fm_menu_node_entry *entry)
{
    return entry->view ? entry->view : entry->list;
}

static unsigned int cursor_row(void)
{
    const volatile unsigned int *row = (const volatile unsigned int *)
        ((uintptr_t)&menu_cursor + MENU_XP5_REGISTRY_CHOICES_MENU_CURSOR_ROW_OFFSET);
    return *row;
}

unsigned int FM_MenuStock_choiceCursorRow(void)
{
    return cursor_row();
}

struct fm_menu_node *FM_MenuStock_lookupChoice(int index, struct fm_menu_node *active)
{
    unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
    for (unsigned int i = 0; i < count; ++i) {
        if (extensions[i]->lookup) {
            struct fm_menu_node *node = extensions[i]->lookup(index, active);
            if (node)
                return node;
        }
    }
    struct fm_menu_node_entry *entry = entry_for(active);
    if (!entry)
        return 0;
    if (entry->list && active == entry->list) {
        if (index == entry->list->index)
            return read_list(entry);
        unsigned int selected = cursor_row();
        if (selected < entry->choice_count && index == entry->choices[selected].node.index)
            return &entry->choices[selected].node;
    }
    for (unsigned int i = 0; i < entry->choice_count; ++i)
        if (active == &entry->choices[i].node) {
            if (index == active->index)
                return active;
            if (index == entry->list->index)
                return read_list(entry);
        }
    return 0;
}

__attribute__((noinline))
static const struct fm_menu_shadow_choice *find_choice(unsigned int setting)
{
    const struct fm_menu_shadow_choice *external = external_choice(menu_cursor);
    if (external && (unsigned int)external->node.setting == setting)
        return external;
    struct fm_menu_node_entry *entry = entry_for(menu_cursor);
    if (!entry || !__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE))
        return 0;
    const struct fm_menu_node *active = menu_cursor;
    /* Only the list's own node or one of its rows has a choice to find. */
    if (active != entry->list && !in_rows(entry, active))
        return 0;
    for (unsigned int i = 0; i < entry->choice_count; ++i)
        if ((unsigned int)entry->choices[i].node.setting == setting &&
            (active == entry->list || active == &entry->choices[i].node))
            return &entry->choices[i];
    return 0;
}

int menu_setting_get_raw(int setting, int index)
{
    const struct fm_menu_shadow_choice *choice = find_choice(setting);
    return choice ? FM_MenuShadow_choiceShown(choice, menu_cursor) : menu_setting_get_raw_impl(setting, index);
}
FM_OVERRIDE(menu_setting_get_raw);

static int stock_value_map(unsigned int setting, int value, int mode, int kind)
{
    const struct fm_menu_shadow_choice *choice = find_choice(setting);
    bool shadow_setting = false;
    const struct fm_menu_shadow_choice *external = external_choice_ext(menu_cursor, &shadow_setting);
    if (choice && shadow_setting && choice == external)
        return (value >= 0 && (unsigned int)value < choice->count) ? value : choice->current(choice->context);
    if (choice && choice != external)
        return FM_MenuShadow_choiceShown(choice, menu_cursor);
    return menu_setting_value_map_impl(setting, value, mode, kind);
}

int menu_setting_value_map(unsigned int setting, int value, int mode, int kind)
{
    FM_MenuStockValueMap map = __atomic_load_n(&value_map_extension, __ATOMIC_ACQUIRE);
    return map ? map(setting, value, mode, kind, stock_value_map)
               : stock_value_map(setting, value, mode, kind);
}
FM_OVERRIDE(menu_setting_value_map);

static int report_mode(int id, int setting, int key, void *parent, void *child)
{
    const struct fm_menu_shadow_choice *choice = find_choice(setting);
    bool shadow_setting = false;
    const struct fm_menu_shadow_choice *external = external_choice_ext(menu_cursor, &shadow_setting);
    /* The stock playback picker uses report mode 2. */
    if (choice && choice == external && !shadow_setting)
        return 0;
    return choice ? 1 : menu_report_mode_whitelist(id, setting, key, parent, child);
}
FM_HOOK_CALL(menu_report_mode_select, menu_report_mode_whitelist, 1, report_mode);
static int report_row_mode(int id, int setting, int key, void *parent, void *child)
{
    /* Mode zero lets the list renderer request the child's value caption. */
    struct fm_menu_node_entry *entry = entry_for(menu_cursor);
    const struct fm_menu_shadow_choice *external = external_choice(menu_cursor);
    if (find_choice(setting))
        return (entry && menu_cursor == entry->list) || (external && menu_cursor != &external->node) ? 0 : 1;
    return menu_report_mode_whitelist(id, setting, key, parent, child);
}
FM_HOOK_CALL(menu_report_mode_query, menu_report_mode_whitelist, 1, report_row_mode);
FM_HOOK_CALL(menu_report_mode_query, menu_report_mode_whitelist, 2, report_row_mode);
FM_HOOK_CALL(menu_report_mode_query, menu_report_mode_whitelist, 3, report_row_mode);

static void render_choices(int x, int y, const void *layout)
{
    typedef void (*render_fn)(int, int, const void *);
    if (__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE)) {
        struct fm_menu_node_entry *entry = entry_for(menu_cursor);
        const struct fm_menu_node *active = menu_cursor;
        const struct fm_menu_shadow_choice *external = external_choice(active);
        if (external && active == &external->node)
            y = 0;
        if (entry)
            for (unsigned int i = 0; i < entry->choice_count; ++i) {
                if (active == &entry->choices[i].node) {
                    /* Match the full-page confirmation renderer's row origin: it
                     * centers the choices on row 3, rounding up, so the first choice
                     * sits on row 3 for one option, row 2 for two or three and row 1
                     * for four. The page draws row 1 at origin 0 and every row below
                     * it one row height lower. */
                    int rows_down = 2 - (int)(entry->choices[i].count / 2);
                    if (rows_down < 0)
                        rows_down = 0;
                    y = rows_down * MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_DRAW_ROW;
                    break;
                }
            }
    }
    ((render_fn)(uintptr_t)MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_DRAW)(x, y, layout);
}

void uilib_draw_widget(const void *widget);

static void render_empty_help_panel(const void *layout)
{
    typedef uintptr_t (*title_fn)(int, int, int);
    if (__atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE)) {
        struct fm_menu_node_entry *entry = entry_for(menu_cursor);
        /* OK can restore the parent cursor before UILIB redraws the detail. */
        uintptr_t title = ((title_fn)(uintptr_t)MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_TITLE)(1, 1, 1);
        const struct fm_menu_shadow_choice *external = external_choice(menu_cursor);
        if (external && title == *(const uint32_t *)external->node.records)
            return;
        if (entry)
            for (unsigned int i = 0; i < entry->choice_count; ++i)
                if (title == *(const uint32_t *)entry->choices[i].node.records)
                    return;
    }
    uilib_draw_widget(layout);
}

/* UILIB arrives after startup. The installer must leave these sites alone
 * until the stock renderer is mapped. The same records give the resident
 * SD card loader the exact words to undo if the image has to retreat. */
#define DRAW_SITE(i) (MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_DRAW_FIRST_SITE + (i) * MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_DRAW_SITE_STRIDE)
#define DRAW_HOOK(i) {DRAW_SITE(i), (uintptr_t)render_choices, 0x94000000u | \
    (((MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_DRAW - DRAW_SITE(i)) >> 2) & 0x03ffffffu), 1}

const FM_LateHook FM_LateHook_deferred_choices[] = {
    DRAW_HOOK(0), DRAW_HOOK(1), DRAW_HOOK(2), DRAW_HOOK(3), DRAW_HOOK(4),
    DRAW_HOOK(5), DRAW_HOOK(6), DRAW_HOOK(7), DRAW_HOOK(8),
    {MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_EMPTY_HELP_SITE, (uintptr_t)render_empty_help_panel,
     MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_EMPTY_HELP_WORD, 1},
};
enum { CHOICE_HOOKS = sizeof FM_LateHook_deferred_choices / sizeof *FM_LateHook_deferred_choices };
_Static_assert(CHOICE_HOOKS == MENU_XP5_REGISTRY_CHOICES_MENU_CHOICE_DRAW_SITE_COUNT + 1,
               "Include every choice drawing site and the help panel");

static int restoreChoices(void *context)
{
    (void)context;
    return FM_LateHook_restoreAll(FM_LateHook_deferred_choices, CHOICE_HOOKS) ? 0 : X70_LIFETIME_BUSY;
}

int FM_MenuStock_prepareChoices(void)
{
    static int held;
    /* Pages are still built between restoreChoices and the end of TEARDOWN,
     * and nothing would undo what a call installs then. */
    if (x70_lifetime_stopping())
        return -1;
    /* Held before the first word changes, so TEARDOWN covers a partial install. */
    if (held <= 0)
        held = x70_lifetime_hold(restoreChoices, 0);
    if (held <= 0)
        return -1;
    for (unsigned int i = 0; i < CHOICE_HOOKS; ++i) {
        FM_LateHookResult result;
        FM_LateHook_apply(&FM_LateHook_deferred_choices[i], &result);
        if (result.result != FM_LateHookStatus_WRITTEN &&
            result.result != FM_LateHookStatus_ALREADY_WRITTEN)
            return -1;
    }
    return 0;
}

int FM_MenuStock_choiceValidity(int setting, unsigned int value)
{
    const struct fm_menu_shadow_choice *choice = find_choice(setting);
    return choice ? (int)(value < choice->count) : -1;
}

/* validity.S answers for the choice settings and replays this stock entry otherwise. */
const unsigned long FM_MenuStock_choiceValidityFrame = MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_VALIDITY_FRAME;
void FM_MenuStock_choiceValidityEntry(void);
/* stp x29, x30, [sp, #-frame]! */
#define VALIDITY_ENTRY \
    (0xa9807bfdu | (((0u - MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_VALIDITY_FRAME / 8u) & 0x7fu) << 15))
FM_HOOK_INSN((X70MOD_ADDRESS)&menu_setting_validity, FM_MenuStock_choiceValidityEntry, VALIDITY_ENTRY);

static const struct fm_menu_shadow_choice *selection(unsigned int event, unsigned int setting)
{
    const struct fm_menu_shadow_choice *choice = event == SELECTION_EVENT ? find_choice(setting) : 0;
    return choice && menu_cursor == &choice->node ? choice : 0;
}

/* Whether an extension holds the open list's highlight back from stock. */
static bool stores_on_confirm(void)
{
    const struct fm_menu_node *active = menu_cursor;
    unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
    for (unsigned int i = 0; i < count; ++i)
        if (extensions[i]->stores_on_confirm && extensions[i]->stores_on_confirm(active))
            return true;
    return false;
}

static int choice_event(uint32_t ev, uint32_t setting, uint32_t option, uint32_t a3,
                        uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7)
{
    /* The selection publishers also run when the highlight moves. */
    if (selection(ev, setting) || (ev == SELECTION_EVENT && stores_on_confirm()))
        return 0;
    return menu_event_post(ev, setting, option, a3, a4, a5, a6, a7);
}
FM_HOOK_CALL(menu_select_publish_fn, menu_event_post, 3, choice_event);
FM_HOOK_CALL(menu_select_publish_fn2, menu_event_post, MENU_XP5_REGISTRY_CHOICES_MENU_SELECT_PUBLISH_FN2_CALL, choice_event);

#ifdef MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_APPLY
/* The setting of a highlight step on its way through stock's command queue, plus one. */
static unsigned int highlight_step;

/* Stock's command loop: apply the setting, then draw the menu again. A
 * highlight step of an owned row needs the drawing alone. */
static void apply_setting(unsigned int setting, unsigned int option)
{
    unsigned int step = setting + 1;
    if (__atomic_compare_exchange_n(&highlight_step, &step, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
        return;
    FM_MenuStockApply apply = __atomic_load_n(&apply_extension, __ATOMIC_ACQUIRE);
    if (apply)
        option = apply(setting, option);
    ((void (*)(unsigned int, unsigned int))(uintptr_t)MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_APPLY)(setting, option);
}
FM_HOOK_BL(MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_APPLY_FIRST_SITE, apply_setting);
FM_HOOK_BL(MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_APPLY_SECOND_SITE, apply_setting);
#endif

static int choice_message(uint32_t ev, uint32_t setting, uint32_t option, uint32_t a3, uint32_t a4)
{
    unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
    unsigned int row = cursor_row();
    for (unsigned int i = 0; i < count; ++i)
        if (extensions[i]->suppress_commit && extensions[i]->suppress_commit(menu_cursor, row))
            return 0;
    bool shadow_setting = false;
    const struct fm_menu_shadow_choice *external = external_choice_ext(menu_cursor, &shadow_setting);
    if (external && (unsigned int)external->node.setting == setting &&
        (menu_cursor != &external->node || shadow_setting)) {
        FM_MenuShadow_choiceCommit(external, option);
        return 0;
    }
    const struct fm_menu_shadow_choice *choice = selection(ev, setting);
    /* This message updates UILIB's selected row. The queued setting event
     * remains suppressed, and the stock write is filtered at consumption. */
    if (!choice || choice == external)
        return menu_msg_send(ev, setting, option, a3, a4);
#ifdef MENU_XP5_REGISTRY_CHOICES_MENU_SETTING_APPLY
    __atomic_store_n(&highlight_step, setting + 1, __ATOMIC_RELEASE);
    return menu_msg_send(ev, setting, option, a3, a4);
#else
    return 0;
#endif
}
FM_HOOK_CALL(menu_setting_commit, menu_msg_send, 1, choice_message);

/* The input reasons for which stock's ui_menu_update_input_state puts the old
 * value back: DISP/BACK is 0x22. OK, the left stick, a half press and PLAY keep
 * the highlighted row. */
static bool discards(int reason)
{
    return reason == 0x22 || reason == 0x24;
}

static int confirm_choice(int mode, int direction, int index, int kind, int reason)
{
    /* Both OK and Back leave the detail; the cursor dispatcher carries the input reason.
     * Q-menu command dial steps enter and exit the child choice with mode 10/11 and reason 0. */
    int committed = 0;
    bool dial_step = (mode == 10 || mode == 11) && reason == 0;
    if (direction == 0x17)
        FM_MenuStock_listLeft(menu_cursor, !discards(reason));
    if (direction == 0x17 && (reason == 0x25 || dial_step) &&
        __atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE)) {
        struct fm_menu_node_entry *entry = entry_for(menu_cursor);
        const struct fm_menu_node *active = menu_cursor;
        const struct fm_menu_shadow_choice *external = external_choice(active);
        if (external && active == &external->node && index == active->index)
            FM_MenuShadow_choiceCommit(external, cursor_row());
        if (reason == 0x25) {
            unsigned int count = __atomic_load_n(&extension_count, __ATOMIC_ACQUIRE);
            unsigned int row = cursor_row();
            for (unsigned int i = 0; i < count; ++i)
                if (extensions[i]->confirm)
                    (void)extensions[i]->confirm(active, row);
        }
        if (entry)
            for (unsigned int i = 0; i < entry->choice_count; ++i) {
                if (active == &entry->choices[i].node && index == active->index) {
                    FM_MenuShadow_choiceCommit(&entry->choices[i], cursor_row());
                    committed = 1;
                    break;
                }
            }
    }
    int result = menu_cursor_change_level(mode, direction, index, kind, reason);
    if (committed) {
        /* UILIB refreshes a row's value text when the highlight moves onto it; draw the list again so the new value shows at once. */
        typedef void (*list_draw_fn)(void);
        ((list_draw_fn)(uintptr_t)MENU_XP5_REGISTRY_CHOICES_MENU_LIST_DRAW)();
    }
    return result;
}
FM_HOOK_CALL(menu_cursor_dispatch_event, menu_cursor_change_level, 2, confirm_choice);
FM_HOOK_CALL(menu_cursor_dispatch_event, menu_cursor_change_level, 13, confirm_choice);
FM_HOOK_CALL(menu_cursor_dispatch_event, menu_cursor_change_level, 18, confirm_choice);

/* A menu closed from inside a list, by a half press or PLAY, or a popup closed
 * with OK or DISP/BACK, leaves it without a level change. */
static void close_from_list(int key, int index, int reason, int setting)
{
    FM_MenuStock_listLeft(menu_cursor, !discards(reason));
    ui_menu_update_input_state(key, index, reason, setting);
}
FM_HOOK_CALL(menu_cursor_dispatch_event, ui_menu_update_input_state, 2, close_from_list);

static int retain_list_key(int mode, int action, int index, int setting)
{
    /* A level return restores the selected row before stock rebuilds the list. */
    struct fm_menu_node_entry *entry = entry_for(menu_cursor);
    if (action == 0x17 && __atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE) &&
        entry && entry->list && menu_cursor == entry->list && index == entry->list->index) {
        unsigned int row = cursor_row();
        if (row < entry->choice_count)
            return entry->list->children[row].key;
    }
    if (action == 0x17 && __atomic_load_n(&FM_MenuStock_configured, __ATOMIC_ACQUIRE) &&
        external_choice(menu_cursor)) {
        unsigned int row = cursor_row();
        if (menu_cursor && menu_cursor->children && row < (unsigned int)menu_cursor->rows_per_page)
            return menu_cursor->children[row].key;
    }
    return menu_rebuild_selected_key(mode, action, index, setting);
}
FM_HOOK_CALL(menu_rebuild_visible_rows, menu_rebuild_selected_key, 1, retain_list_key);
