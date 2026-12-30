/* XPP MY MENU registration and mixed native-table adapter. */
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "xpp_menu_context.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_my_menu.h"
#include "xpp_settings.h"
#include "../../settings/generated/my_menu.generated.h"
#include <string.h>

#ifdef FM_SETTINGS_NAMED_DOCUMENTS
/* The shared menu engine still recognizes its own synthetic header. No
 * legacy records, boot subscriptions or hooks are emitted in this build. */
struct menu_table xpp_menu_my_menu_table;
struct menu_row xpp_menu_my_menu_rows[] = {{XPP_MENU_ROW_END, 0}};
unsigned int xpp_menu_my_menu_row_count(void) { return 0; }
unsigned int xpp_menu_my_menu_home_list_for_key(unsigned int key) { (void)key; return 0; }
#else

enum {
    MY_MENU_KEY = XPP_MY_MENU_KEY,
    MY_MENU_SELECT_FIRST = XPP_MY_MENU_SELECT_FIRST,
    MY_MENU_SLOT_FIRST = XPP_MY_MENU_SLOT_FIRST,
    MY_MENU_ITEM_NONE = XPP_MY_MENU_ITEM_NONE,
    MY_MENU_CAPACITY = XPP_MY_MENU_CAPACITY,
    MY_MENU_ADD_IMAGE = 0,
    MY_MENU_ADD_FOCUS = 1,
    MY_MENU_ADD_REC = 2,
    MY_MENU_ADD_FLASH = 3,
    MY_MENU_ADD_MOVIE = 4,
    MY_MENU_ADD_SETUP = 5,
    MY_MENU_ADD_GROUPS = 6,
    MY_MENU_ADD_SETUP_SHOW_ID = XPP_MY_MENU_ADD_SETUP_SHOW_ID,
    MY_MENU_CANDIDATES = XPP_MENU_ENTRIES + XPP_MENU_PAGES,
    ADD_IMAGE_STOCK_ROWS = XPP_MY_MENU_ADD_IMAGE_STOCK_ROWS,
    ADD_FOCUS_STOCK_ROWS = XPP_MY_MENU_ADD_FOCUS_STOCK_ROWS,
    ADD_REC_STOCK_ROWS = XPP_MY_MENU_ADD_REC_STOCK_ROWS,
    ADD_FLASH_STOCK_ROWS = XPP_MY_MENU_ADD_FLASH_STOCK_ROWS,
    ADD_MOVIE_STOCK_ROWS = XPP_MY_MENU_ADD_MOVIE_STOCK_ROWS,
    ADD_SETUP_STOCK_ROWS = XPP_MY_MENU_ADD_SETUP_STOCK_ROWS,
    MY_MENU_ADD_MAX_ROWS = XPP_MY_MENU_ADD_MAX_ROWS,
};

/* A group's ADD ITEMS list must hold every row the card can offer there: its stock rows
 * plus each declared entry and page. The adapter drops a whole group when the list is too
 * small (the X-T20 52-mod card lost I.Q. at a 63-row bound: 18 stock rows + 46 mod rows). */
_Static_assert(XPP_MY_MENU_ADD_MAX_ROWS >=
               XPP_MY_MENU_ADD_IMAGE_STOCK_ROWS + XPP_MENU_ENTRIES + XPP_MENU_PAGES,
               "XPP_MY_MENU_ADD_MAX_ROWS must cover a group's stock rows and every declared row");
/* Focal's list reader scans at most XPP_FOCAL_MENU_MAX_ROWS rows of a table. */
_Static_assert(XPP_FOCAL_MENU_MAX_ROWS >= XPP_MY_MENU_ADD_MAX_ROWS,
               "Focal's row cap must cover the ADD ITEMS list");

struct my_menu_row {
    unsigned int key;
    unsigned int child;
    unsigned int label_word;
    unsigned int slot;
    int setting_index;
};

extern char menu_node[];
extern volatile unsigned char ui_mode, menu_open;
extern __attribute__((long_call)) unsigned int setp_get_body(unsigned int property, unsigned int bank);
extern __attribute__((long_call)) void backup_set(unsigned int property, unsigned int value, unsigned int bank);
extern char my_menu_tab_table[], my_menu_tab_rows[], my_menu_tab_resources[];
extern char my_menu_setting_table[];
extern char my_menu_add_table[];
extern char my_menu_add_image_table[], my_menu_add_image_rows[], my_menu_add_image_resources[];
extern char my_menu_add_focus_table[], my_menu_add_focus_rows[], my_menu_add_focus_resources[];
extern char my_menu_add_rec_table[], my_menu_add_rec_rows[], my_menu_add_rec_resources[];
extern char my_menu_add_flash_table[], my_menu_add_flash_rows[], my_menu_add_flash_resources[];
extern char my_menu_add_movie_table[], my_menu_add_movie_rows[], my_menu_add_movie_resources[];
extern char my_menu_add_setup_table[], my_menu_add_setup_rows[], my_menu_add_setup_resources[];
extern char my_menu_rank_table[], my_menu_rank_rows[], my_menu_rank_resources[];
extern char my_menu_remove_table[], my_menu_remove_rows[], my_menu_remove_resources[];
extern const char __x70mod_region_start[], __x70mod_region_end[];
extern const char __x70mod_data_region_ro_end[] __attribute__((weak));
extern const char __x70mod_data_region_end[] __attribute__((weak));

struct menu_table xpp_menu_my_menu_table;
/* Stock can retain these list headers during a redraw. Before the adapter
 * publishes their contents, each row table is a valid empty stock list. */
/* The zero-initialized MY MENU scratch is too large for the executable region,
 * so it links into the data region's zero-filled storage (X70_DATA_REGION_ZERO,
 * as focalized-ui's flight record does); the X70 build links it into .bss. The
 * row tables with stock's empty-list terminator keep their initializer and stay
 * writable beside the code. */
#define MY_MENU_ZERO(name) X70_DATA_REGION_ZERO(name)
struct menu_row xpp_menu_my_menu_rows[MY_MENU_CAPACITY + 1] = {{XPP_MENU_ROW_END, 0}};
static struct menu_resource my_menu_resources[MY_MENU_CAPACITY] MY_MENU_ZERO(my_menu_resources);
static struct menu_table add_tables[MY_MENU_ADD_GROUPS], rank_table, remove_table;
static struct menu_row add_rows[MY_MENU_ADD_MAX_ROWS + 1] = {{XPP_MENU_ROW_END, 0}};
static struct menu_resource add_resources[MY_MENU_ADD_MAX_ROWS] MY_MENU_ZERO(add_resources);
static struct menu_row rank_rows[MY_MENU_CAPACITY + 1] = {{XPP_MENU_ROW_END, 0}};
static struct menu_row remove_rows[MY_MENU_CAPACITY + 1] = {{XPP_MENU_ROW_END, 0}};
static struct menu_resource rank_resources[MY_MENU_CAPACITY] MY_MENU_ZERO(rank_resources);
static struct menu_resource remove_resources[MY_MENU_CAPACITY] MY_MENU_ZERO(remove_resources);
static struct menu_table insert_table;
static struct menu_row insert_rows[MY_MENU_CAPACITY + 1] = {{XPP_MENU_ROW_END, 0}};
static struct menu_resource insert_resources[MY_MENU_CAPACITY] MY_MENU_ZERO(insert_resources);
static struct {
    unsigned int words[8];
    unsigned char states[MY_MENU_ADD_MAX_ROWS];
    unsigned int key, position;
} insert;
static struct xpp_menu_registered_row registered_rows[MY_MENU_CANDIDATES] MY_MENU_ZERO(registered_rows);
static unsigned int registered_row_count, add_row_count, add_current_group;
/* The group (one-based) whose ADD ITEMS list did not fit, 0 while every group fits. A
 * walkthrough reads it; the capacity static asserts above keep it 0 for a valid card. */
unsigned int my_menu_add_overflow;

static const struct menu_row *const stock_add_rows[MY_MENU_ADD_GROUPS] = {
    (const struct menu_row *)my_menu_add_image_rows,
    (const struct menu_row *)my_menu_add_focus_rows,
    (const struct menu_row *)my_menu_add_rec_rows,
    (const struct menu_row *)my_menu_add_flash_rows,
    (const struct menu_row *)my_menu_add_movie_rows,
    (const struct menu_row *)my_menu_add_setup_rows,
};
static const struct menu_resource *const stock_add_resources[MY_MENU_ADD_GROUPS] = {
    (const struct menu_resource *)my_menu_add_image_resources,
    (const struct menu_resource *)my_menu_add_focus_resources,
    (const struct menu_resource *)my_menu_add_rec_resources,
    (const struct menu_resource *)my_menu_add_flash_resources,
    (const struct menu_resource *)my_menu_add_movie_resources,
    (const struct menu_resource *)my_menu_add_setup_resources,
};
static settings_my_menu_t my_menu_settings_state MY_MENU_ZERO(my_menu_settings_state);
static char my_menu_settings_buffer[2048] MY_MENU_ZERO(my_menu_settings_buffer);
static unsigned int my_menu_row_count;
static unsigned int my_menu_mod_count;
static unsigned int my_menu_refreshing;
/* Set when the registered rows or MY MENU contents may have changed; the next
 * menu step rebuilds. Starts set so the first step builds. */
static unsigned int my_menu_refresh_pending = 1;
static unsigned int add_built;   /* add_current_group holds a built table */
static unsigned int my_menu_combined_full;
static struct my_menu_row merged_rows[MY_MENU_CAPACITY];
static struct menu_table *parent_override_child;
static struct menu_table *parent_override_context;
static unsigned int parent_override_parent;

static struct x70_settings_file my_menu_settings;

static unsigned int current_table(void)
{
    return *(volatile unsigned int *)menu_node;
}

static int menu_open_in_supported_mode(void)
{
    return xpp_menu_context_open(ui_mode, menu_open);
}

static unsigned int identity_length(const char *identity)
{
    unsigned int length;
    if (!identity) return 0;
    for (length = 0; length <= 63; ++length)
        if (!identity[length]) return length;
    return 0;
}

static int has_identity(const char *identity)
{
    unsigned int i;
    if (!identity) return 0;
    for (i = 0; i < my_menu_settings_state.items.n; ++i)
        if (!strcmp(identity, my_menu_settings_state.items.items[i].name)) return 1;
    return 0;
}

static int setting_index_for(const char *identity)
{
    unsigned int i;
    if (!identity) return -1;
    for (i = 0; i < my_menu_settings_state.items.n; ++i)
        if (!strcmp(identity, my_menu_settings_state.items.items[i].name)) return (int)i;
    return -1;
}

static int decode_my_menu(const char *text, int length)
{
    settings_my_menu_t candidate;
    unsigned int i, j;
    if (json_parse_settings_my_menu_with_len(text, (size_t)length, &candidate)) return -22;
    if (candidate.items.n > MY_MENU_CAPACITY) return -22;
    for (i = 0; i < candidate.items.n; ++i) {
        const char *name = candidate.items.items[i].name;
        if (!identity_length(name) || candidate.items.items[i].position < 0 ||
            candidate.items.items[i].position >= MY_MENU_CAPACITY) return -22;
        for (j = 0; j < i; ++j)
            if (!strcmp(name, candidate.items.items[j].name)) return -22;
    }
    my_menu_settings_state = candidate;
    my_menu_refresh_pending = 1;
    return 1;
}

static int encode_my_menu(struct x70_json_writer *writer)
{
    return json_emit_settings_my_menu(&my_menu_settings_state, 0, writer);
}

X70_SHARED static struct x70_settings_file my_menu_settings =
    X70_SETTINGS_SECTION("my_menu", decode_my_menu, encode_my_menu,
                         my_menu_settings_buffer, sizeof my_menu_settings_buffer, 0);
XPP_SETTINGS_FILE(my_menu_settings);

static unsigned int stock_add_table_pointer(unsigned int group)
{
    static char *const tables[MY_MENU_ADD_GROUPS] = {
        my_menu_add_image_table, my_menu_add_focus_table, my_menu_add_rec_table,
        my_menu_add_flash_table, my_menu_add_movie_table, my_menu_add_setup_table,
    };
    return group < MY_MENU_ADD_GROUPS ? (unsigned int)tables[group] : 0;
}

static unsigned int add_table_pointer(unsigned int group)
{
    return group < MY_MENU_ADD_GROUPS ? (unsigned int)&add_tables[group] : 0;
}

/* Stock resolves the Add rail through each linked table's header. Accept the
 * full index, low index byte or table ID supplied by stock. */
static int add_group_for_table_id(unsigned int key)
{
    unsigned int group;
    for (group = 0; group < MY_MENU_ADD_GROUPS; ++group) {
        const struct menu_table *stock = (const struct menu_table *)stock_add_table_pointer(group);
        if (key == stock->id || key == stock->index || key == (stock->index & 0xffu)) return (int)group;
    }
    return -1;
}

static int add_group_for_table(unsigned int table)
{
    unsigned int group;
    for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
        if (table == add_table_pointer(group)) return (int)group;
    return -1;
}

static int add_group_for_stock_table(unsigned int table)
{
    unsigned int group;
    for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
        if (table == stock_add_table_pointer(group)) return (int)group;
    return -1;
}

static unsigned int add_group_for_list(unsigned int list)
{
    if (list == XPP_MENU_SETUP_IMAGE) return MY_MENU_ADD_IMAGE;
    if (list == XPP_MENU_SETUP_AFMF) return MY_MENU_ADD_FOCUS;
    if (list == XPP_MENU_SETUP_SHOOTING) return MY_MENU_ADD_REC;
    if (list == XPP_MENU_SETUP_MOVIE) return MY_MENU_ADD_MOVIE;
    if (list == XPP_MENU_SETUP_SAVE_DATA || list == XPP_MENU_SETUP_ROOT ||
        list == XPP_MENU_SETUP_BUTTONS || list == XPP_MENU_SETUP_SCREEN ||
        list == XPP_MENU_SETUP_USER) return MY_MENU_ADD_SETUP;
#ifdef XPP_MENU_CONNECTION
    if (list == XPP_MENU_SETUP_CONNECTION) return MY_MENU_ADD_SETUP;
#endif
    return MY_MENU_ADD_GROUPS;
}

static unsigned int stock_item_key(unsigned int slot)
{
    return xpp_menu_effective_key(MY_MENU_SELECT_FIRST + slot);
}

static int stock_slot_empty(unsigned int slot)
{
    unsigned int key = stock_item_key(slot);
    return key == MY_MENU_ITEM_NONE;
}

static unsigned int stock_count(unsigned int slots[MY_MENU_CAPACITY])
{
    unsigned int count = 0, slot;
    for (slot = 0; slot < MY_MENU_CAPACITY; ++slot)
        if (!stock_slot_empty(slot)) slots[count++] = slot;
    return count;
}

static unsigned int stock_count_only(void)
{
    unsigned int count = 0, slot;
    for (slot = 0; slot < MY_MENU_CAPACITY; ++slot)
        if (!stock_slot_empty(slot)) ++count;
    return count;
}

/* The stock slot keys the last refresh saw. Stock's own Add, RANK and REMOVE flows change the slots
 * without passing through the mod, so a change here also marks the merged lists stale. */
static unsigned int my_menu_seen_keys[MY_MENU_CAPACITY];

static void note_stock_keys(void)
{
    unsigned int slot;
    for (slot = 0; slot < MY_MENU_CAPACITY; ++slot) my_menu_seen_keys[slot] = stock_item_key(slot);
}

static int stock_keys_changed(void)
{
    unsigned int slot;
    for (slot = 0; slot < MY_MENU_CAPACITY; ++slot)
        if (my_menu_seen_keys[slot] != stock_item_key(slot)) return 1;
    return 0;
}

/* Whether the next menu step must rebuild: a mod-side change set the flag, or stock changed its slots. */
static int refresh_due(void)
{
    if (!my_menu_refresh_pending && !my_menu_refreshing && stock_keys_changed()) my_menu_refresh_pending = 1;
    return my_menu_refresh_pending;
}

static int registered_row_for_identity(const char *identity, struct xpp_menu_registered_row *row)
{
    unsigned int i;
    if (!identity) return 0;
    for (i = 0; i < registered_row_count; ++i)
        if (registered_rows[i].identity && !strcmp(identity, registered_rows[i].identity)) {
            if (row) *row = registered_rows[i];
            return 1;
        }
    return 0;
}

static int registered_row_for_key(unsigned int key, struct xpp_menu_registered_row *row)
{
    unsigned int i;
    for (i = 0; i < registered_row_count; ++i)
        if (registered_rows[i].identity && registered_rows[i].key == key) {
            if (row) *row = registered_rows[i];
            return 1;
        }
    return 0;
}

static int active_row_for_setting(unsigned int setting, struct xpp_menu_registered_row *row)
{
    if (!x70_settings_loaded(&my_menu_settings) ||
        setting >= my_menu_settings_state.items.n) return 0;
    return registered_row_for_identity(my_menu_settings_state.items.items[setting].name, row) &&
        identity_length(row->identity);
}

struct mod_candidate {
    struct xpp_menu_registered_row row;
    unsigned int setting;
    int position;
};

/* Shared scratch stays off the UI task stack; refresh_state and combined_full hold the guard. */
static struct mod_candidate my_menu_candidate_work[MY_MENU_CAPACITY];
static struct mod_candidate my_menu_candidate_moving_work;
static struct xpp_menu_registered_row my_menu_candidate_row_work;
static unsigned int my_menu_stock_slots[MY_MENU_CAPACITY];
static unsigned char my_menu_occupied[MY_MENU_CAPACITY];

static unsigned int collect_mod_candidates(struct mod_candidate candidates[MY_MENU_CAPACITY])
{
    struct xpp_menu_registered_row *row = &my_menu_candidate_row_work;
    unsigned int count = 0, i, j;
    if (!x70_settings_loaded(&my_menu_settings)) return 0;
    for (i = 0; i < my_menu_settings_state.items.n && count < MY_MENU_CAPACITY; ++i) {
        if (!active_row_for_setting(i, row)) continue;
        candidates[count].row = *row;
        candidates[count].setting = i;
        candidates[count].position = my_menu_settings_state.items.items[i].position;
        ++count;
    }
    for (i = 1; i < count; ++i) {
        my_menu_candidate_moving_work = candidates[i];
        for (j = i; j > 0; --j) {
            struct mod_candidate *previous = &candidates[j - 1];
            int after = previous->position > my_menu_candidate_moving_work.position ||
                (previous->position == my_menu_candidate_moving_work.position &&
                 strcmp(previous->row.identity, my_menu_candidate_moving_work.row.identity) > 0);
            if (!after) break;
            candidates[j] = *previous;
        }
        candidates[j] = my_menu_candidate_moving_work;
    }
    return count;
}

static unsigned int current_mod_count(void)
{
    unsigned int count = 0, i;
    if (!x70_settings_loaded(&my_menu_settings)) return 0;
    for (i = 0; i < my_menu_settings_state.items.n && count < MY_MENU_CAPACITY; ++i)
        if (active_row_for_setting(i, &my_menu_candidate_row_work)) ++count;
    return count;
}

static int combined_full_locked(void)
{
    return stock_count_only() + current_mod_count() >= MY_MENU_CAPACITY;
}

static int combined_full(void)
{
    if (my_menu_refreshing) return my_menu_combined_full;
    my_menu_refreshing = 1;
    my_menu_combined_full = combined_full_locked();
    my_menu_refreshing = 0;
    return my_menu_combined_full;
}

static unsigned int stock_add_count(unsigned int group)
{
    static const unsigned char counts[MY_MENU_ADD_GROUPS] = {
        ADD_IMAGE_STOCK_ROWS, ADD_FOCUS_STOCK_ROWS, ADD_REC_STOCK_ROWS,
        ADD_FLASH_STOCK_ROWS, ADD_MOVIE_STOCK_ROWS, ADD_SETUP_STOCK_ROWS,
    };
    return group < MY_MENU_ADD_GROUPS ? counts[group] : 0;
}

static void build_add_table_locked(unsigned int group)
{
    const struct menu_table *stock_table;
    const struct menu_row *stock_rows;
    const struct menu_resource *stock_resources;
    unsigned int count, i, n, row_count_total;
    if (group >= MY_MENU_ADD_GROUPS) return;
    stock_table = (const struct menu_table *)stock_add_table_pointer(group);
    stock_rows = stock_add_rows[group];
    stock_resources = stock_add_resources[group];
    count = stock_add_count(group);
    n = count;
    for (i = 0; i < count; ++i) add_rows[i] = stock_rows[i], add_resources[i] = stock_resources[i];
    if (!my_menu_combined_full) {
        row_count_total = registered_row_count;
        for (i = 0; i < row_count_total; ++i) {
            const struct xpp_menu_registered_row *candidate = &registered_rows[i];
            if (!candidate->identity ||
                !identity_length(candidate->identity) ||
                add_group_for_list(candidate->home_list) != group) continue;
            if (n == MY_MENU_ADD_MAX_ROWS) {
                /* The static assert above keeps this unreachable while the list covers the
                 * card's declarations. If one still exceeds it, leave the native group
                 * available and record it, so a walkthrough fails instead of rows vanishing. */
                my_menu_add_overflow = group + 1;
                add_built = 0;
                return;
            }
            /* Stock draws an add row as addable (blue) when its child is a location step
             * (position property); the group's own step stands in. The key hook consumes OK and
             * RIGHT on mod rows, so stock never enters it for one. */
            add_rows[n] = (struct menu_row){candidate->key, stock_rows[0].child};
            add_resources[n] = stock_resources[0];
            add_resources[n++].words[1] = candidate->label_word;
        }
    }
    add_rows[n] = (struct menu_row){XPP_MENU_ROW_END, 0};
    add_row_count = n;
    add_current_group = group;
    add_built = 1;
    add_tables[group] = *stock_table;
    add_tables[group].rows = add_rows;
    add_tables[group].resources = add_resources;
}

static unsigned int insert_mod_rows(struct my_menu_row output[MY_MENU_CAPACITY],
                                    const unsigned int slots[MY_MENU_CAPACITY],
                                    unsigned int stock_rows,
                                    const struct mod_candidate candidates[MY_MENU_CAPACITY],
                                    unsigned int candidates_count)
{
    unsigned int included = candidates_count, total, i, position, next = 0, stock_index = 0;
    memset(my_menu_occupied, 0, sizeof my_menu_occupied);
    if (included > MY_MENU_CAPACITY - stock_rows) included = MY_MENU_CAPACITY - stock_rows;
    total = stock_rows + included;
    for (i = 0; i < included; ++i) {
        /* Reserve a position for each later mod row. If stock slots have
         * disappeared, this keeps the saved mod order as the gaps close. */
        unsigned int limit = stock_rows + i;
        position = (unsigned int)candidates[i].position;
        if (position > limit) position = limit;
        if (position < next) position = next;
        next = position + 1;
        output[position] = (struct my_menu_row){
            candidates[i].row.key, (unsigned int)candidates[i].row.child,
            candidates[i].row.label_word, 0, (int)candidates[i].setting,
        };
        my_menu_occupied[position] = 1;
    }
    for (i = 0; i < total; ++i)
        if (!my_menu_occupied[i]) {
            output[i] = (struct my_menu_row){
                MY_MENU_SLOT_FIRST + slots[stock_index],
                ((const struct menu_row *)my_menu_tab_rows)[slots[stock_index]].child,
                0, slots[stock_index], -1,
            };
            ++stock_index;
        }
    return total;
}

static void build_native_lists(void)
{
    struct mod_candidate *candidates = my_menu_candidate_work;
    unsigned int *slots = my_menu_stock_slots;
    unsigned int stock_rows, candidates_count, included, i;
    const struct menu_table *stock_table = (const struct menu_table *)my_menu_tab_table;
    const struct menu_row *stock_root_rows = (const struct menu_row *)my_menu_tab_rows;
    const struct menu_resource *stock_root_resources = (const struct menu_resource *)my_menu_tab_resources;
    stock_rows = stock_count(slots);
    candidates_count = collect_mod_candidates(candidates);
    my_menu_combined_full = stock_rows + candidates_count >= MY_MENU_CAPACITY;
    my_menu_row_count = insert_mod_rows(merged_rows, slots, stock_rows, candidates, candidates_count);
    my_menu_mod_count = my_menu_row_count - (stock_rows < MY_MENU_CAPACITY ? stock_rows : MY_MENU_CAPACITY);

    for (i = 0; i < my_menu_row_count; ++i) {
        struct my_menu_row *row = &merged_rows[i];
        if (row->setting_index < 0) {
            unsigned int slot = row->slot;
            xpp_menu_my_menu_rows[i] = stock_root_rows[slot];
            my_menu_resources[i] = stock_root_resources[slot];
        } else {
            /* Stock's MY MENU resources are all zero: it draws a slot row from the stored item. A mod row
             * is no slot, so it takes the resource its home list draws it with (row template and label). */
            struct xpp_menu_registered_row home;
            const struct menu_resource *resource = registered_row_for_key(row->key, &home) ?
                xpp_menu_registered_row_resource(home.home_list, row->key) : 0;
            xpp_menu_my_menu_rows[i] = (struct menu_row){row->key, row->child};
            my_menu_resources[i] = resource ? *resource : stock_root_resources[0];
            my_menu_resources[i].words[1] = row->label_word;
        }
    }
    xpp_menu_my_menu_rows[my_menu_row_count] = (struct menu_row){XPP_MENU_ROW_END, 0};
    xpp_menu_my_menu_table = *stock_table;
    xpp_menu_my_menu_table.rows = xpp_menu_my_menu_rows;
    xpp_menu_my_menu_table.resources = my_menu_resources;

    included = my_menu_mod_count ? my_menu_row_count : MY_MENU_CAPACITY;
    for (i = 0; i < included; ++i) {
        const struct menu_row *stock_rank = (const struct menu_row *)my_menu_rank_rows;
        const struct menu_row *stock_remove = (const struct menu_row *)my_menu_remove_rows;
        const struct menu_resource *stock_rank_res = (const struct menu_resource *)my_menu_rank_resources;
        const struct menu_resource *stock_remove_res = (const struct menu_resource *)my_menu_remove_resources;
        if (!my_menu_mod_count) {
            rank_rows[i] = stock_rank[i];
            remove_rows[i] = stock_remove[i];
            rank_resources[i] = stock_rank_res[i];
            remove_resources[i] = stock_remove_res[i];
        } else if (merged_rows[i].setting_index < 0) {
            unsigned int slot = merged_rows[i].slot;
            rank_rows[i] = stock_rank[slot];
            remove_rows[i] = stock_remove[slot];
            rank_resources[i] = stock_rank_res[slot];
            remove_resources[i] = stock_remove_res[slot];
        } else {
            rank_rows[i] = (struct menu_row){merged_rows[i].key, stock_rank[i].child};
            remove_rows[i] = (struct menu_row){merged_rows[i].key, stock_remove[i].child};
            rank_resources[i] = stock_rank_res[0];
            remove_resources[i] = stock_remove_res[0];
            rank_resources[i].words[1] = merged_rows[i].label_word;
            remove_resources[i].words[1] = merged_rows[i].label_word;
        }
    }
    rank_rows[included] = (struct menu_row){XPP_MENU_ROW_END, 0};
    remove_rows[included] = (struct menu_row){XPP_MENU_ROW_END, 0};
    rank_table = *(const struct menu_table *)my_menu_rank_table;
    rank_table.rows = rank_rows;
    rank_table.resources = rank_resources;
    remove_table = *(const struct menu_table *)my_menu_remove_table;
    remove_table.rows = remove_rows;
    remove_table.resources = remove_resources;
}

static void restore_parent_override(void)
{
    if (!parent_override_child) return;
    parent_override_child->parent = parent_override_parent;
    parent_override_child = 0;
    parent_override_context = 0;
}

static int writable_table_range(unsigned int address, unsigned int start, unsigned int end)
{
    return start && address >= start && address <= end && end - address >= sizeof(struct menu_table);
}

static int mod_owned_menu_table(const struct menu_table *table)
{
    unsigned int address = (unsigned int)table;
    /* The combined image can move engine tables into its zero-filled data
     * region. Read-only assets and stock tables never qualify. */
    return address && !(address & 3u) &&
        (writable_table_range(address, (unsigned int)__x70mod_region_start,
                             (unsigned int)__x70mod_region_end) ||
         writable_table_range(address, (unsigned int)__x70mod_data_region_ro_end,
                             (unsigned int)__x70mod_data_region_end));
}

static void refresh_state(unsigned int table, unsigned int requested_group)
{
    int group;
    if (my_menu_refreshing) return;
    my_menu_refreshing = 1;
    {
        int count = xpp_menu_registered_rows(registered_rows, MY_MENU_CANDIDATES);
        registered_row_count = count < 0 ? 0u : (unsigned int)count;
    }
    note_stock_keys();
    build_native_lists();
    group = add_group_for_table(table);
    if (group >= 0) build_add_table_locked((unsigned int)group);
    if (requested_group < MY_MENU_ADD_GROUPS && (int)requested_group != group)
        build_add_table_locked(requested_group);
    my_menu_refresh_pending = 0;
    my_menu_refreshing = 0;
}

static int refresh_table(unsigned int table)
{
    if (table == (unsigned int)my_menu_setting_table ||
        table == (unsigned int)&xpp_menu_my_menu_table ||
        table == (unsigned int)&rank_table || table == (unsigned int)&remove_table) return 1;
    return add_group_for_table(table) >= 0 || add_group_for_stock_table(table) >= 0;
}

static int registered_group_has_rows(unsigned int group)
{
    unsigned int i;
    for (i = 0; i < registered_row_count; ++i)
        if (registered_rows[i].identity && identity_length(registered_rows[i].identity) &&
            add_group_for_list(registered_rows[i].home_list) == group) return 1;
    return 0;
}

/* The group's add table, rebuilt only when stale. Stock looks the rail's lists
 * up on every redraw, so a lookup must not rebuild the whole state each time. */
static int ensure_add_table(unsigned int group)
{
    if (my_menu_refreshing) return 0;
    if (refresh_due())
        refresh_state(current_table(), group);
    else if (!add_built || add_current_group != group) {
        my_menu_refreshing = 1;
        build_add_table_locked(group);
        my_menu_refreshing = 0;
    }
    return add_built && add_current_group == group;
}

const struct menu_table *xpp_menu_my_menu_add_preview(unsigned int group)
{
    if (group >= MY_MENU_ADD_GROUPS) return 0;
    if (ensure_add_table(group)) return &add_tables[group];
    return (const struct menu_table *)stock_add_table_pointer(group);
}

/* The rail enters the MY MENU tab through its row's child, stock's own table (the rail's rows are read-only
 * data), and counts and marks that table's rows. With mod rows the combined table takes its place at the next
 * event, as the add lists do: its rows, counts (node words 4, 6 and 7) and row states (bytes from +32), stock's
 * rows keeping the state stock gave their slot and the mod rows available. */
/* Stock enters MY MENU, RANK ITEMS and REMOVE ITEMS through a row's child (its own
 * slot-ordered table) and computes the row states for it. While mod rows exist, the
 * mod's merged copy takes its place: stock slots keep their state, mod rows are
 * available, and the counts cover the merged rows. */
static void enter_combined(struct menu_table *combined)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    volatile unsigned char *state = (volatile unsigned char *)menu_node + 32;
    unsigned char stock_state[MY_MENU_CAPACITY];
    unsigned int i, shown = 0;
    for (i = 0; i < MY_MENU_CAPACITY; ++i) stock_state[i] = state[i];
    for (i = 0; i < my_menu_row_count; ++i) {
        const struct my_menu_row *row = &merged_rows[i];
        state[i] = row->setting_index < 0 && row->slot < MY_MENU_CAPACITY ? stock_state[row->slot] : 0;
        if (state[i] != 3) ++shown;
    }
    for (; i < MY_MENU_CAPACITY; ++i) state[i] = 3;
    node[2] = node[3] = 0;
    for (i = 0; i < my_menu_row_count; ++i)
        if (state[i] <= 1) { node[2] = i; break; }
    node[3] = node[2];
    node[4] = shown;
    node[5] = 0;
    node[6] = node[7] = my_menu_row_count;
    node[0] = (unsigned int)combined;
}

static int has_mod_rows(void);

/* The table the last refresh saw: stock's rank table is both RANK ITEMS (entered from MY MENU SETTING) and an
 * added stock item's location step (entered from an add list), and only RANK ITEMS takes the merged copy. */
static unsigned int my_menu_previous_table;
static unsigned int add_image_up;
static int stock_remove_pending;
static unsigned int rank_source = MY_MENU_CAPACITY;

/* Stock removes a slot by its cursor and visible count. Give it the native
 * slot map before it builds the confirmation so mod rows cannot enter the
 * stock slots it shifts. */
static void enter_stock_remove(unsigned int slot)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    volatile unsigned char *state = (volatile unsigned char *)menu_node + 32;
    unsigned char stock_state[MY_MENU_CAPACITY];
    unsigned int i, visible = 0, shown = 0;
    memset(stock_state, 3, sizeof stock_state);
    for (i = 0; i < my_menu_row_count; ++i)
        if (merged_rows[i].setting_index < 0)
            stock_state[merged_rows[i].slot] = state[i];
    for (i = 0; i < MY_MENU_CAPACITY; ++i) {
        state[i] = stock_state[i];
        if (state[i] == 3) continue;
        if (i < slot) ++visible;
        ++shown;
    }
    node[2] = slot;
    node[3] = visible;
    node[4] = shown;
    node[5] = 0;
    node[6] = node[7] = MY_MENU_CAPACITY;
    node[0] = (unsigned int)my_menu_remove_table;
    stock_remove_pending = 1;
}

void xpp_menu_my_menu_refresh(void)
{
    unsigned int table, previous;
    int active;
    if (my_menu_refreshing) return;
    active = menu_open_in_supported_mode();
    table = current_table();
    previous = my_menu_previous_table;
    my_menu_previous_table = table;
    if (!active || table != (unsigned int)&rank_table) rank_source = MY_MENU_CAPACITY;
    if (add_image_up) {
        int group = xpp_menu_my_menu_add_group((const struct menu_table *)table);
        if (!active || group != MY_MENU_ADD_IMAGE) {
            add_image_up = 0;
            /* Continue stock's backward wrap through SET UP. Explicit rail
             * selection still enters the augmented SET UP list. */
            if (active && group == MY_MENU_ADD_SETUP) (void)xpp_menu_post_key(2);
        }
    }
    if (parent_override_child && (!active || table == (unsigned int)parent_override_context))
        restore_parent_override();
    if (stock_remove_pending) {
        if (!active || table == (unsigned int)my_menu_setting_table)
            stock_remove_pending = 0;
        else if (table == (unsigned int)my_menu_remove_table) {
            stock_remove_pending = 0;
            if (refresh_due()) refresh_state(table, MY_MENU_ADD_GROUPS);
            if (has_mod_rows()) enter_combined(&remove_table);
            return;
        }
    }
    /* Entering stock's MY MENU, RANK or REMOVE table after stock changed its slots: rebuild first. */
    if (active && (table == (unsigned int)my_menu_tab_table ||
                   (previous == (unsigned int)my_menu_setting_table &&
                    (table == (unsigned int)my_menu_rank_table || table == (unsigned int)my_menu_remove_table))) &&
        refresh_due())
        refresh_state(table, MY_MENU_ADD_GROUPS);
    if (active && !refresh_due() && has_mod_rows()) {
        if (table == (unsigned int)my_menu_tab_table) { enter_combined(&xpp_menu_my_menu_table); return; }
        if (previous == (unsigned int)my_menu_setting_table) {
            if (table == (unsigned int)my_menu_rank_table) { enter_combined(&rank_table); return; }
            if (table == (unsigned int)my_menu_remove_table) { enter_combined(&remove_table); return; }
        }
    }
    if (!active || !refresh_table(table)) return;
    {
        /* Stock enters a group list through the rail row's child (its stock table);
         * the mod's copy with the registered rows takes its place in the node. */
        int group = add_group_for_stock_table(table);
        if (group >= 0) {
            if (ensure_add_table((unsigned int)group) && registered_group_has_rows((unsigned int)group)) {
                volatile unsigned int *node = (volatile unsigned int *)menu_node;
                unsigned int stock_rows = stock_add_count((unsigned int)group);
                /* Stock counted its own rows on entry: shown rows (node word 4) and the rows its cursor
                 * step walks (words 6 and 7). The mod rows follow them; extend each count once. */
                if (node[6] == stock_rows && node[7] == stock_rows) {
                    volatile unsigned char *states = (volatile unsigned char *)menu_node + 32;
                    for (unsigned int row = stock_rows; row < add_row_count; ++row) states[row] = 0;
                    node[4] += add_row_count - stock_rows;
                    node[6] = node[7] = add_row_count;
                }
                node[0] = add_table_pointer((unsigned int)group);
            }
        } else if (my_menu_refresh_pending) {
            group = add_group_for_table(table);
            refresh_state(table, group < 0 ? MY_MENU_ADD_GROUPS : (unsigned int)group);
        }
    }
    if (table == (unsigned int)&remove_table && my_menu_row_count &&
        ((volatile unsigned int *)menu_node)[2] >= my_menu_row_count)
        ((volatile unsigned int *)menu_node)[2] = my_menu_row_count - 1;
}

unsigned int xpp_menu_my_menu_row_count(void)
{
    return my_menu_row_count;
}

static int has_mod_rows(void)
{
    return my_menu_mod_count != 0;
}

/* In REC the rail step after SET UP goes to MY MENU only when stock's own item
 * count is non-zero, so a MY MENU holding only mod rows was skipped. Stock's count
 * passes through unchanged; only an empty stock list with mod rows reads as one
 * item, while the menu is open in a supported mode. */
extern char my_menu_rail_count_call[], my_menu_stock_count[];
static unsigned int my_menu_rail_count(void)
{
    unsigned int count = ((unsigned int (*)(void))my_menu_stock_count)();
    if (count || my_menu_refreshing || !menu_open_in_supported_mode()) return count;
    if (refresh_due()) refresh_state(current_table(), MY_MENU_ADD_GROUPS);
    return has_mod_rows() ? 1 : 0;
}
X70MOD_RECORD(X70MOD_KIND_BL, &my_menu_rail_count_call, &my_menu_rail_count,
              FM_STOCK_WORD(my_menu_rail_count_call), "MY MENU rail item count");

/* Opening the tab, stock writes each selector's item key and table into its own tab rows and
 * their resources; the merged copy was taken earlier. Its stock rows follow the live ones before stock
 * reads them. */
static void sync_stock_slot_rows(void)
{
    const struct menu_row *live = (const struct menu_row *)my_menu_tab_rows;
    const struct menu_resource *live_resources = (const struct menu_resource *)my_menu_tab_resources;
    unsigned int i;
    for (i = 0; i < my_menu_row_count && i < MY_MENU_CAPACITY; ++i)
        if (merged_rows[i].setting_index < 0 && merged_rows[i].slot < MY_MENU_CAPACITY) {
            xpp_menu_my_menu_rows[i] = live[merged_rows[i].slot];
            my_menu_resources[i] = live_resources[merged_rows[i].slot];
        }
}

struct menu_table *xpp_menu_my_menu_table_for_key(unsigned int key, int opening_tab)
{
    int group;
    unsigned int table = current_table();
    if (!menu_open_in_supported_mode()) return 0;
    if (opening_tab && key == MY_MENU_KEY) {
        refresh_state(table, MY_MENU_ADD_GROUPS);
        if (has_mod_rows()) return &xpp_menu_my_menu_table;
    }
    if (table == (unsigned int)&insert_table && key == insert_table.id) return &insert_table;
    /* With the merged tab open, stock resolves the tab by key again for its row count and row drawer
     * (menu_row_info): stock's own table there has an empty slot (state 3, hidden) where a mod row is. */
    if (key == MY_MENU_KEY && table == (unsigned int)&xpp_menu_my_menu_table && has_mod_rows()) {
        sync_stock_slot_rows();
        return &xpp_menu_my_menu_table;
    }
    /* The rail resolves a group's list by key, and so does the list's own row
     * drawer (menu_row_info) once the list is open: answering stock's table there
     * reports every mod row past stock's count as state 3, never drawn. */
    group = add_group_for_table_id(key);
    if (group >= 0 && (table == (unsigned int)my_menu_add_table ||
                       add_group_for_table(table) == group ||
                       add_group_for_stock_table(table) == group)) {
        if (!ensure_add_table((unsigned int)group)) return 0;
        if (registered_group_has_rows((unsigned int)group)) return &add_tables[group];
    }
    if (table == (unsigned int)my_menu_setting_table && (key == XPP_MY_MENU_RANK_KEY || key == XPP_MY_MENU_REMOVE_KEY)) {
        refresh_state(table, MY_MENU_ADD_GROUPS);
        if (key == XPP_MY_MENU_RANK_KEY && has_mod_rows()) return &rank_table;
        if (key == XPP_MY_MENU_REMOVE_KEY && has_mod_rows()) return &remove_table;
    }
    return 0;
}

struct menu_table *xpp_menu_my_menu_presented_tab(void)
{
    if (menu_open_in_supported_mode() && !my_menu_refreshing && my_menu_refresh_pending)
        refresh_state(current_table(), MY_MENU_ADD_GROUPS);
    if (!has_mod_rows()) return (struct menu_table *)my_menu_tab_table;
    sync_stock_slot_rows();
    return &xpp_menu_my_menu_table;
}

int xpp_menu_my_menu_add_group(const struct menu_table *table)
{
    int group = add_group_for_table((unsigned int)table);
    return group >= 0 ? group : add_group_for_stock_table((unsigned int)table);
}

int xpp_menu_my_menu_position_list(const struct menu_table *table)
{
    return table && (table->property == XPP_MY_MENU_POSITION_PROPERTY || table == &rank_table ||
                     table == &insert_table || table == (const struct menu_table *)my_menu_rank_table);
}

unsigned int xpp_menu_my_menu_editor_item_key(const struct menu_table *table, unsigned int row)
{
    if (table != &insert_table) return (unsigned int)table->rows[row].key;
    if (row == insert.position) return insert.key;
    return merged_rows[row - (row > insert.position)].key;
}

unsigned int xpp_menu_my_menu_home_list_for_key(unsigned int key)
{
    struct xpp_menu_registered_row row;
    return registered_row_for_key(key, &row) ? row.home_list : 0;
}

static int candidate_in_group(unsigned int key, unsigned int group)
{
    struct xpp_menu_registered_row row;
    return registered_row_for_key(key, &row) &&
        add_group_for_list(row.home_list) == group && identity_length(row.identity);
}

static int candidate_selected(unsigned int key)
{
    struct xpp_menu_registered_row row;
    return registered_row_for_key(key, &row) && has_identity(row.identity);
}

static int custom_row_identity(unsigned int key, const char **identity)
{
    struct xpp_menu_registered_row row;
    if (!registered_row_for_key(key, &row) || !identity_length(row.identity)) return 0;
    *identity = row.identity;
    return 1;
}

static int full_add_table(unsigned int table)
{
    unsigned int group;
    for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
        if (table == add_table_pointer(group) || table == stock_add_table_pointer(group)) return 1;
    return 0;
}

/* The rail row that opens the MY MENU tab: the tab table's parent is the rail, and the row is the one whose
 * child is the tab table. Stock gives it no selectable state while its own selector list is empty. */
static int my_menu_rail_key(unsigned int key)
{
    const struct menu_table *tab = (const struct menu_table *)my_menu_tab_table;
    const struct menu_table *rail = (const struct menu_table *)tab->parent;
    const struct menu_row *row;
    unsigned int i;
    if (!rail || !rail->rows) return 0;
    for (i = 0, row = (const struct menu_row *)rail->rows; i < XPP_MY_MENU_RAIL_MAX_ROWS && row[i].key != XPP_MENU_ROW_END; ++i)
        if (row[i].child == (unsigned int)my_menu_tab_table) return row[i].key == key;
    return 0;
}

/* A key of one of stock's used MY MENU slots (the tab table's rows hold every slot, used or empty). */
static int stock_slot_key(unsigned int key)
{
    const struct menu_row *rows = (const struct menu_row *)my_menu_tab_rows;
    unsigned int slot;
    for (slot = 0; slot < MY_MENU_CAPACITY; ++slot)
        if (!stock_slot_empty(slot) && rows[slot].key == key) return 1;
    return 0;
}

static unsigned int table_property(unsigned int table)
{
    return ((const struct menu_table *)table)->property;
}

/* Whether key is MY MENU SETTING's RANK ITEMS or REMOVE ITEMS row. */
static int setting_row_edits_list(unsigned int key)
{
    const struct menu_row *row = (const struct menu_row *)((const struct menu_table *)my_menu_setting_table)->rows;
    unsigned int i;
    for (i = 0; i < XPP_MY_MENU_RAIL_MAX_ROWS && row[i].key != XPP_MENU_ROW_END; ++i)
        if (row[i].key == key)
            return row[i].child == (unsigned int)my_menu_rank_table ||
                   row[i].child == (unsigned int)my_menu_remove_table;
    return 0;
}

int xpp_menu_my_menu_candidate_checked(const struct menu_table *table, unsigned int key)
{
    int group = xpp_menu_my_menu_add_group(table);
    if (group < 0) return 0;
    if (candidate_in_group(key, (unsigned int)group)) return candidate_selected(key);
    if (table->property != MY_MENU_SELECT_FIRST || key == MY_MENU_ITEM_NONE) return 0;
    for (unsigned int slot = 0; slot < MY_MENU_CAPACITY; ++slot)
        if (my_menu_seen_keys[slot] == key) return 1;
    return 0;
}

int xpp_menu_my_menu_request(unsigned int property, unsigned int key, unsigned int *answer)
{
    unsigned int table = current_table(), group;
    const char *identity;
    if (!answer || !menu_open_in_supported_mode()) return 0;
    if (table == (unsigned int)&insert_table && property == insert_table.property) {
        *answer = 0;
        return 1;
    }
    /* Rail row states: 0 a tab of the current mode, 3 a tab of the other mode (stock switches modes when
     * the cursor moves there), 2 hidden. With its own selector list empty stock hides the MY MENU row in
     * REC (2) and marks it 3 in SET-UP. Mod rows alone keep it a REC tab: only the REC answer changes. */
    if (property == XPP_MENUCOM_PROPERTY && ui_mode == XPP_UI_MODE_REC && my_menu_rail_key(key)) {
        if (!my_menu_refreshing && refresh_due()) refresh_state(table, MY_MENU_ADD_GROUPS);
        if (!has_mod_rows()) return 0;
        *answer = 0;
        return 1;
    }
    /* MY MENU SETTING: with its own list empty stock greys RANK ITEMS and REMOVE ITEMS; mod rows keep them. */
    if (table == (unsigned int)my_menu_setting_table && property == table_property(table) &&
        setting_row_edits_list(key)) {
        if (!my_menu_refreshing && refresh_due()) refresh_state(table, MY_MENU_ADD_GROUPS);
        if (!has_mod_rows()) return 0;
        *answer = 0;
        return 1;
    }
    /* Entering the tab (from the rail) or RANK/REMOVE ITEMS, stock marks its own table's rows and goes back when
     * none is available. With mod rows, the empty slots answer available; the merged table replaces it at the next
     * event. */
    if ((table == (unsigned int)my_menu_tab_table ||
         ((table == (unsigned int)my_menu_rank_table || table == (unsigned int)my_menu_remove_table) &&
          my_menu_previous_table == (unsigned int)my_menu_setting_table)) && property == table_property(table) &&
        !refresh_due() && has_mod_rows() && !stock_slot_key(key)) {
        *answer = 0;
        return 1;
    }
    /* Entering a tab, stock asks for each row's state (the tab's property, 6) and goes back to the rail when no
     * row is available. Stock does not know the mod rows of the MY MENU list: they are available. */
    if (table == (unsigned int)&xpp_menu_my_menu_table && property == XPP_MENUCOM_PROPERTY &&
        custom_row_identity(key, &identity)) {
        *answer = 0;
        return 1;
    }
    if (full_add_table(table) && property == MY_MENU_SELECT_FIRST) {
        if (combined_full()) { *answer = 2; return 1; }
        for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
            if (table == add_table_pointer(group) && candidate_in_group(key, group)) {
                *answer = 0;   /* added or not: stock draws a checked row (1) from the row key's own label, which a mod key lacks */
                return 1;
            }
    }
    if ((table == (unsigned int)&rank_table || table == (unsigned int)&remove_table) &&
        property == XPP_MY_MENU_EDIT_PROPERTY && custom_row_identity(key, &identity)) {
        *answer = 0;
        return 1;
    }
    return 0;
}

int xpp_menu_my_menu_dependency(unsigned int property, unsigned int key, unsigned int *answer)
{
    unsigned int table = current_table(), group;
    const char *identity;
    if (!answer || !menu_open_in_supported_mode()) return 0;
    if (full_add_table(table) && property == MY_MENU_SELECT_FIRST) {
        if (combined_full()) {
            *answer = 0;
            return 1;
        }
        /* Only the mod rows: the copy also lists stock's rows, which stock answers. */
        for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
            if (table == add_table_pointer(group) && candidate_in_group(key, group)) {
                *answer = candidate_selected(key) ? 0 : 1;
                return 1;
            }
    }
    if ((table == (unsigned int)&rank_table || table == (unsigned int)&remove_table) &&
        property == XPP_MY_MENU_EDIT_PROPERTY && custom_row_identity(key, &identity)) {
        *answer = 1;
        return 1;
    }
    return 0;
}

static int save_state(void)
{
    if (!x70_settings_loaded(&my_menu_settings)) return 0;
    FM_NativeSettingsRequestSave(&my_menu_settings, 0);
    return 1;
}

static int add_identity(const struct xpp_menu_registered_row *row, unsigned int position)
{
    unsigned int count, i;
    if (!row || !row->identity || !identity_length(row->identity) ||
        !x70_settings_loaded(&my_menu_settings) || candidate_selected(row->key) || combined_full()) return 0;
    count = my_menu_settings_state.items.n;
    if (count == MY_MENU_CAPACITY) {
        for (i = 0; i < count;) {
            struct xpp_menu_registered_row existing;
            if (registered_row_for_identity(my_menu_settings_state.items.items[i].name, &existing)) {
                ++i;
                continue;
            }
            memmove(&my_menu_settings_state.items.items[i], &my_menu_settings_state.items.items[i + 1],
                    (count - i - 1) * sizeof my_menu_settings_state.items.items[0]);
            --count;
            my_menu_settings_state.items.n = count;
        }
    }
    if (count >= MY_MENU_CAPACITY) return 0;
    /* Update the visible assignments using their current merged order.
     * Keep names from other builds so those assignments still round-trip. */
    for (i = 0; i < my_menu_row_count; ++i) {
        struct xpp_menu_registered_row existing;
        if (merged_rows[i].setting_index < 0 ||
            !registered_row_for_key(merged_rows[i].key, &existing)) continue;
        int setting = setting_index_for(existing.identity);
        if (setting >= 0)
            my_menu_settings_state.items.items[setting].position = (int32_t)(i + (i >= position));
    }
    my_menu_settings_state.items.items[count].position = (int32_t)position;
    strcpy(my_menu_settings_state.items.items[count].name, row->identity);
    my_menu_settings_state.items.n = count + 1;
    save_state();
    my_menu_refresh_pending = 1;
    return 1;
}

static int remove_identity(const char *identity)
{
    int found = setting_index_for(identity);
    unsigned int count;
    if (found < 0) return 0;
    count = my_menu_settings_state.items.n;
    memmove(&my_menu_settings_state.items.items[found], &my_menu_settings_state.items.items[found + 1],
            (count - (unsigned int)found - 1) * sizeof my_menu_settings_state.items.items[0]);
    my_menu_settings_state.items.n = count - 1;
    save_state();
    my_menu_refresh_pending = 1;
    return 1;
}

int xpp_menu_my_menu_apply(unsigned int property, unsigned int key)
{
    unsigned int table = current_table(), group;
    const char *identity;
    if (!menu_open_in_supported_mode()) return 0;
    if (table == (unsigned int)&insert_table && property == insert_table.property) return 1;
    if (full_add_table(table) && property == MY_MENU_SELECT_FIRST) {
        for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
            if (table == add_table_pointer(group) && candidate_in_group(key, group)) return 1;
    }
    if ((table == (unsigned int)&rank_table || table == (unsigned int)&remove_table) &&
        property == XPP_MY_MENU_EDIT_PROPERTY && custom_row_identity(key, &identity)) return 1;
    return 0;
}

static struct menu_row *rows_for_table(unsigned int table, unsigned int *count)
{
    unsigned int group;
    if (table == (unsigned int)&xpp_menu_my_menu_table) {
        *count = my_menu_row_count;
        return xpp_menu_my_menu_rows;
    }
    if (table == (unsigned int)&rank_table) {
        *count = my_menu_mod_count ? my_menu_row_count : MY_MENU_CAPACITY;
        return rank_rows;
    }
    if (table == (unsigned int)&remove_table) {
        *count = my_menu_mod_count ? my_menu_row_count : MY_MENU_CAPACITY;
        return remove_rows;
    }
    for (group = 0; group < MY_MENU_ADD_GROUPS; ++group)
        if (table == add_table_pointer(group)) {
            if (add_current_group != group) return 0;
            *count = add_row_count;
            return add_rows;
        }
    return 0;
}

static void prepare_child_parent(unsigned int table, unsigned int cursor_row)
{
    unsigned int count;
    struct menu_row *rows = rows_for_table(table, &count);
    struct xpp_menu_registered_row row;
    struct menu_table *child;
    if (!rows || cursor_row >= count ||
        !registered_row_for_key(rows[cursor_row].key, &row) ||
        !mod_owned_menu_table(row.child)) return;
    child = (struct menu_table *)row.child;
    if (parent_override_child) restore_parent_override();
    parent_override_child = child;
    parent_override_parent = child->parent;
    parent_override_context = (struct menu_table *)table;
    child->parent = table;
}

static int mod_row_at(unsigned int row, unsigned int *setting)
{
    if (row >= my_menu_row_count || merged_rows[row].setting_index < 0) return 0;
    *setting = (unsigned int)merged_rows[row].setting_index;
    return 1;
}

static int move_rank_row(unsigned int row, unsigned int target)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    volatile unsigned char *states = (volatile unsigned char *)menu_node + 32;
    const struct my_menu_row moving = merged_rows[row];
    const unsigned char state = states[row];
    unsigned int slots[MY_MENU_CAPACITY], values[MY_MENU_CAPACITY], count = 0;
    if (row == target) return 1;
    /* The selector properties have separate raw values and menu keys.
     * The stock row setter for the first selector only notifies the UI,
     * so move the raw values through the stock settings writer. */
    if (moving.setting_index < 0) {
        for (unsigned int i = 0; i < my_menu_row_count; ++i) {
            const struct my_menu_row *item = &merged_rows[i];
            if (item->setting_index >= 0) continue;
            slots[count++] = item->slot;
            values[item->slot] = setp_get_body(MY_MENU_SELECT_FIRST + item->slot, 0);
        }
    }
    if (target < row) {
        memmove(&merged_rows[target + 1], &merged_rows[target], (row - target) * sizeof merged_rows[0]);
        for (unsigned int i = row; i > target; --i) states[i] = states[i - 1u];
    } else {
        memmove(&merged_rows[row], &merged_rows[row + 1], (target - row) * sizeof merged_rows[0]);
        for (unsigned int i = row; i < target; ++i) states[i] = states[i + 1u];
    }
    merged_rows[target] = moving;
    for (unsigned int i = 0, stock = 0; i < my_menu_row_count; ++i) {
        const struct my_menu_row *item = &merged_rows[i];
        if (item->setting_index >= 0) {
            my_menu_settings_state.items.items[item->setting_index].position = (int32_t)i;
        } else if (stock < count) {
            const unsigned int slot = slots[stock++];
            if (slot != item->slot)
                backup_set(MY_MENU_SELECT_FIRST + slot, values[item->slot], 0);
        }
    }
    save_state();
    my_menu_refresh_pending = 1;
    states[target] = state;
    node[2] = target;
    node[3] = xpp_menu_current_visible_cursor();
    refresh_state((unsigned int)&rank_table, MY_MENU_ADD_GROUPS);
    x70_menu_redraw();
    return 1;
}

/* Stock's direction handlers only know the native group's candidate range.
 * Move through the augmented portion here and give the left boundary and
 * transitions between groups back to the native handler. */
static int move_add_cursor(unsigned int group, unsigned int row, unsigned int key)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    const unsigned int stock_rows = stock_add_count(group);
    const int direction = key == XPP_KEY_UP ? -1 : 1;
    int next = (int)row + direction;
    while (next >= 0 && (unsigned int)next < add_row_count &&
           !xpp_menu_current_row_selectable((unsigned int)next)) next += direction;
    if (next < 0 || (unsigned int)next >= add_row_count ||
        (row < stock_rows && (unsigned int)next < stock_rows)) return 0;
    node[2] = (unsigned int)next;
    node[3] = xpp_menu_current_visible_cursor();
    x70_menu_redraw();
    return 1;
}

static unsigned int stock_add_label(unsigned int key)
{
    const struct menu_table *setup_show = 0;
    for (unsigned int group = 0; group < MY_MENU_ADD_GROUPS; ++group)
        for (unsigned int row = 0; row < stock_add_count(group); ++row) {
            const struct menu_row *candidate = &stock_add_rows[group][row];
            if (candidate->key == key) return stock_add_resources[group][row].words[1];
            if (group == MY_MENU_ADD_SETUP && candidate->child) {
                const struct menu_table *child = (const struct menu_table *)candidate->child;
                if (child->id == MY_MENU_ADD_SETUP_SHOW_ID) setup_show = child;
            }
        }
    if (setup_show && setup_show->rows && setup_show->resources)
        for (unsigned int row = 0;
             row < MY_MENU_ADD_MAX_ROWS && setup_show->rows[row].key != XPP_MENU_ROW_END; ++row)
            if (setup_show->rows[row].key == key) return setup_show->resources[row].words[1];
    return 0;
}

unsigned int xpp_menu_my_menu_editor_label(const struct menu_table *table, unsigned int row)
{
    unsigned int slot;
    if (table == &rank_table || table == &remove_table) {
        if (row >= my_menu_row_count || merged_rows[row].setting_index >= 0) return 0;
        slot = merged_rows[row].slot;
    } else if (table == (const struct menu_table *)my_menu_remove_table && row < MY_MENU_CAPACITY) {
        slot = row;
    } else {
        return 0;
    }
    return stock_add_label(stock_item_key(slot));
}

static void place_insert_row(unsigned int position, unsigned int label)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    const struct menu_table *stock = (const struct menu_table *)my_menu_rank_table;
    unsigned int source = 0;
    for (unsigned int i = 0; i <= my_menu_row_count; ++i) {
        unsigned int caption = label;
        if (i != position) {
            const struct my_menu_row *row = &merged_rows[source++];
            caption = row->setting_index >= 0 ? row->label_word :
                stock->resources[row->slot].words[1];
            if (!caption) caption = stock_add_label(stock_item_key(row->slot));
        }
        insert_rows[i] = stock->rows[i];
        insert_resources[i] = stock->resources[i];
        insert_resources[i].words[1] = caption;
    }
    insert_rows[my_menu_row_count + 1] = (struct menu_row){XPP_MENU_ROW_END, 0};
    insert.position = position;
    node[2] = node[3] = position;
}

static void open_insert(const struct xpp_menu_registered_row *row)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    volatile unsigned char *states = (volatile unsigned char *)menu_node + 32;
    const struct menu_table *stock = (const struct menu_table *)my_menu_rank_table;
    if (!x70_settings_loaded(&my_menu_settings) || candidate_selected(row->key) || combined_full()) return;
    for (unsigned int i = 0; i < 8; ++i) insert.words[i] = node[i];
    for (unsigned int i = 0; i < add_row_count; ++i) insert.states[i] = states[i];
    insert.key = row->key;
    insert_table = *stock;
    insert_table.parent = insert.words[0];
    insert_table.rows = insert_rows;
    insert_table.resources = insert_resources;
    place_insert_row(my_menu_row_count, row->label_word);
    for (unsigned int i = 0; i < MY_MENU_CAPACITY; ++i)
        states[i] = i <= my_menu_row_count ? 0 : 3;
    node[1] = (node[1] & 0xffff0000u) | insert_table.id;
    node[4] = node[6] = node[7] = my_menu_row_count + 1;
    node[5] = 0;
    node[0] = (unsigned int)&insert_table;
    x70_menu_redraw();
}

static int insert_key_press(unsigned int key)
{
    volatile unsigned int *node = (volatile unsigned int *)menu_node;
    volatile unsigned char *states = (volatile unsigned char *)menu_node + 32;
    struct xpp_menu_registered_row row;
    if (key == XPP_KEY_UP || key == XPP_KEY_DOWN) {
        unsigned int count = my_menu_row_count + 1;
        unsigned int position = (insert.position + (key == XPP_KEY_UP ? count - 1 : 1)) % count;
        if (registered_row_for_key(insert.key, &row)) place_insert_row(position, row.label_word);
    } else if (key == XPP_KEY_EXE_M || key == XPP_KEY_RIGHT || key == XPP_KEY_LEFT || key == XPP_KEY_DISP_B) {
        if ((key == XPP_KEY_EXE_M || key == XPP_KEY_RIGHT) && registered_row_for_key(insert.key, &row))
            (void)add_identity(&row, insert.position);
        for (unsigned int i = 0; i < add_row_count; ++i) states[i] = insert.states[i];
        if (refresh_due()) refresh_state(insert.words[0], MY_MENU_ADD_GROUPS);
        for (unsigned int i = 1; i < 8; ++i) node[i] = insert.words[i];
        node[0] = insert.words[0];
    } else {
        return 0;
    }
    x70_menu_redraw();
    return 1;
}

int xpp_menu_my_menu_key_press(unsigned int table, unsigned int key, unsigned int cursor_row)
{
    unsigned int setting, count;
    struct menu_row *rows;
    const char *identity;
    if (!menu_open_in_supported_mode()) return 0;
    if (table == (unsigned int)&insert_table) return insert_key_press(key);
    add_image_up = key == XPP_KEY_UP && cursor_row == 0 &&
        xpp_menu_my_menu_add_group((const struct menu_table *)table) == MY_MENU_ADD_IMAGE;
    rows = rows_for_table(table, &count);
    if (!rows || cursor_row >= count) return 0;
    if (table == (unsigned int)&rank_table) {
        if (key == XPP_KEY_EXE_M || key == XPP_KEY_RIGHT) {
            /* Stock's mover indexes only selector slots. In the combined
             * list, let stock browse and commit the picked row here. */
            if (rank_source >= count) {
                rank_source = cursor_row;
                return 1;
            }
            const unsigned int source = rank_source;
            rank_source = MY_MENU_CAPACITY;
            return move_rank_row(source, cursor_row);
        }
        if (rank_source < count) {
            if (key != XPP_KEY_LEFT && key != XPP_KEY_DISP_B) return 0;
            rank_source = MY_MENU_CAPACITY;
            return 1;
        }
        if ((key == XPP_KEY_UP || key == XPP_KEY_DOWN) && mod_row_at(cursor_row, &setting)) {
            const unsigned int target = cursor_row + (key == XPP_KEY_UP ? -1u : 1u);
            return target >= count || move_rank_row(cursor_row, target);
        }
    }
    if (key == XPP_KEY_UP || key == XPP_KEY_DOWN) {
        int group = add_group_for_table(table);
        if (group >= 0 && move_add_cursor((unsigned int)group, cursor_row, key)) return 1;
    }
    if (key == XPP_KEY_EXE_M || key == XPP_KEY_RIGHT) {
        unsigned int g;
        struct xpp_menu_registered_row row;
        /* The location step edits the mixed list without writing stock's selector slots. */
        for (g = 0; g < MY_MENU_ADD_GROUPS; ++g)
            if (table == add_table_pointer(g) && candidate_in_group(rows[cursor_row].key, g)) {
                if (registered_row_for_key(rows[cursor_row].key, &row)) open_insert(&row);
                return 1;
            }
        if (table == (unsigned int)&xpp_menu_my_menu_table || full_add_table(table)) {
            prepare_child_parent(table, cursor_row);
        } else if (table == (unsigned int)&remove_table) {
            if (!mod_row_at(cursor_row, &setting)) {
                enter_stock_remove(merged_rows[cursor_row].slot);
                return 0;
            }
            if (key != XPP_KEY_EXE_M) return 1;
            volatile unsigned int *node = (volatile unsigned int *)menu_node;
            volatile unsigned char *states = (volatile unsigned char *)menu_node + 32;
            identity = my_menu_settings_state.items.items[setting].name;
            if (!remove_identity(identity)) return 0;
            for (unsigned int row = cursor_row; row + 1 < count; ++row)
                states[row] = states[row + 1];
            states[count - 1] = 3;
            if (node[4]) --node[4];
            node[6] = node[7] = count - 1;
            if (count > 1) {
                node[2] = cursor_row < count - 1 ? cursor_row : count - 2;
                node[3] = xpp_menu_current_visible_cursor();
            } else {
                node[2] = node[3] = 0;
                (void)xpp_menu_post_key(4);
            }
            /* Publish the shorter table before a redraw can read the new
             * cursor map against old rows and captions. */
            refresh_state(table, MY_MENU_ADD_GROUPS);
            x70_menu_redraw();
            return 1;
        }
    }
    return 0;
}

/* menu_parent_position(level, out, flag) fills a list record (the UI list model) for the
 * table `-level` steps up the node: its parent list and the parent row whose child it is (row key at +0xc
 * and +0x10, index at +0x14 and +0x18, page at +0x20). The ADD ITEMS group copies, the merged MY MENU
 * tab and the RANK/REMOVE copies are no parent row's child, so stock finds no row and answers row 0 with
 * its key and page. Stock runs first; only that answer is corrected, to the row of the copy's stock table,
 * at the BLs that fill the UI list record. (The rail marker reads another word: see my_menu_list_row.) */
const struct menu_table *xpp_menu_my_menu_stock_table(const struct menu_table *table)
{
    int group = add_group_for_table((unsigned int)table);
    if (group >= 0) return (const struct menu_table *)stock_add_table_pointer((unsigned int)group);
    if (table == &rank_table || table == &insert_table)
        return (const struct menu_table *)my_menu_rank_table;
    if (table == &remove_table) return (const struct menu_table *)my_menu_remove_table;
    return table;
}

static unsigned int stock_counterpart(unsigned int table)
{
    int group = add_group_for_table(table);
    if (group >= 0) return stock_add_table_pointer((unsigned int)group);
    if (table == (unsigned int)&xpp_menu_my_menu_table) return (unsigned int)my_menu_tab_table;
    if (table == (unsigned int)&rank_table) return (unsigned int)my_menu_rank_table;
    if (table == (unsigned int)&remove_table) return (unsigned int)my_menu_remove_table;
    return 0;
}

extern char menu_parent_position[];
extern char menu_parent_position_call_1[], menu_parent_position_call_2[], menu_parent_position_call_3[],
    menu_parent_position_call_4[], menu_parent_position_call_5[], menu_parent_position_call_6[],
    menu_parent_position_call_7[], menu_parent_position_call_8[];
static unsigned int menu_parent_position_call(int level, unsigned char *out, unsigned int flag)
{
    unsigned int (*stock_call)(int, unsigned char *, unsigned int), result, stock, i, found = 0, index = 0;
    unsigned short key = 0, property = 0;
    const struct menu_table *table, *parent;
    unsigned int *record = (unsigned int *)out;
    /* Flag 0 starts at the node chain's table with the record's index (halfword at +1) and property
     * (+8), read before stock replaces them; flag 1 starts at the node's table. */
    if (out && !flag) {
        key = (unsigned short)(out[1] | out[2] << 8);
        property = (unsigned short)(out[8] | out[9] << 8);
    }
    /* The stock function lies beyond BL reach of the mod region: call it through a register. */
    __asm__("" : "=r"(stock_call) : "0"(menu_parent_position));
    result = stock_call(level, out, flag);
    if (!result || level >= 0 || !out || !menu_open_in_supported_mode()) return result;
    table = (const struct menu_table *)current_table();
    if (!flag)
        while (table && !(table->index == key && table->property == property))
            table = (const struct menu_table *)table->parent;
    for (; table && level < -1; ++level) table = (const struct menu_table *)table->parent;
    if (!table || !(stock = stock_counterpart((unsigned int)table))) return result;
    parent = (const struct menu_table *)table->parent;
    if (!parent || !parent->rows || !parent->rows_per_page) return result;
    for (i = 0; i < XPP_MY_MENU_PARENT_MAX_ROWS && parent->rows[i].key != XPP_MENU_ROW_END; ++i) {
        if (parent->rows[i].child == (unsigned int)table) return result;    /* stock found it */
        if (parent->rows[i].child == stock && !found) found = 1, index = i;
    }
    if (!found) return result;
    record[3] = record[4] = parent->rows[index].key;
    record[5] = record[6] = index;
    record[8] = (index + parent->rows_per_page) / parent->rows_per_page;
    return result;
}
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_1, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_1), "list record of the parent row, level -2");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_2, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_2), "list record of the parent row, level -3");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_3, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_3), "list record of the parent row, level 0");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_4, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_4), "list record of the parent row, level -2");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_5, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_5), "list record of the parent row, level -1");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_6, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_6), "parent row record by index and property, level -1");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_7, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_7), "parent row record by index and property, level -2");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_parent_position_call_8, &menu_parent_position_call,
              FM_STOCK_WORD(menu_parent_position_call_8), "parent row record by index and property, level -1");

/* The ADD ITEMS rail marks row n while menu_list_row() == n - 1 (UI list record word +4). Stock leaves
 * 0 there for a group list it did not build (the mod's copy), so every copied group marked I.Q. While a
 * copied group list is open, its stock table's row on the rail is answered instead. */
extern char menu_list_row_call_1[], menu_list_row_call_2[], menu_list_row_call_3[], menu_list_row_call_4[];
extern unsigned int menu_list_row(void);
unsigned int my_menu_list_row(void)
{
    const struct menu_table *table, *rail;
    unsigned int stock, i;
    int group;
    if (menu_open_in_supported_mode()) {
        table = (const struct menu_table *)current_table();
        group = table ? add_group_for_table((unsigned int)table) : -1;
        if (group >= 0 && (stock = stock_add_table_pointer((unsigned int)group)) != (unsigned int)table &&
            (rail = (const struct menu_table *)table->parent) && rail->rows)
            for (i = 0; i < XPP_MY_MENU_RAIL_MAX_ROWS && rail->rows[i].key != XPP_MENU_ROW_END; ++i)
                if (rail->rows[i].child == stock) return i;
    }
    return menu_list_row();
}
X70MOD_RECORD(X70MOD_KIND_BL, &menu_list_row_call_1, &my_menu_list_row,
              FM_STOCK_WORD(menu_list_row_call_1), "ADD ITEMS rail row, REC rail-row predicate");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_list_row_call_2, &my_menu_list_row,
              FM_STOCK_WORD(menu_list_row_call_2), "ADD ITEMS rail row, rail-row predicate");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_list_row_call_3, &my_menu_list_row,
              FM_STOCK_WORD(menu_list_row_call_3), "ADD ITEMS rail row, sixth-row predicate");
X70MOD_RECORD(X70MOD_KIND_BL, &menu_list_row_call_4, &my_menu_list_row,
              FM_STOCK_WORD(menu_list_row_call_4), "ADD ITEMS rail row, UI state snapshot");

static void late_start(void)
{
    xpp_menu_my_menu_refresh();
}
XPP_LATE_START(late_start);

#endif
