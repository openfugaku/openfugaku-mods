/* A window too small for every caption. Draws read through the real getter in
 * the order measured on the stock menu: the title first, and the old list or
 * detail again after the cursor has left it. */
#include <assert.h>
#include <string.h>

#include "fm_choice_list.h"
#include "fm_fujimod_page.h"
#include "fm_late_hooks.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_uilib_text.h"
#include "resources_xp5_text_target.generated.h"
#include "x70_lifetime.h"

enum {
    FIRST = RESOURCES_XP5_TEXT_UILIB_TEXT_FIRST,
    CAPACITY = RESOURCES_XP5_TEXT_UILIB_TEXT_LAST - FIRST + 1,
    LISTS = 3,
    ROWS = 18,
    OPTIONS = 11
};

extern unsigned int FM_UilibText_count;

volatile uint8_t text_ready = 1;
void FM_UilibText_width(void) {}
void FM_UilibText_height(void) {}
void FM_UilibText_pitch(void) {}
void FM_UilibText_utf16(void) {}
void FM_LateHook_apply(const FM_LateHook *hook, FM_LateHookResult *result)
{
    (void)hook;
    result->result = FM_LateHookStatus_WRITTEN;
}
static unsigned int restored;
int FM_LateHook_restoreAll(const FM_LateHook *hooks, unsigned int count)
{
    (void)hooks;
    restored += count;
    return 1;
}

static struct fm_menu_node page;
static const struct fm_menu_node choice_layout;
static struct fm_menu_row initial_rows[2];
static uint32_t initial_records[2][FM_MENU_RECORD_BYTES / 4];
static int page_failures;

int FM_FujimodPage_attachPublished(uint32_t title, uint32_t caption)
{
    if (page_failures) {
        --page_failures;
        return -1;
    }
    initial_rows[0].key = 0x291;
    initial_rows[1].key = FM_MENU_END_KEY;
    initial_records[0][0] = title;
    initial_records[0][4] = caption;
    page.children = initial_rows;
    page.records = (unsigned char *)initial_records;
    return 0;
}
struct fm_menu_node *FM_MenuStock_page(void) { return page.children ? &page : NULL; }
const struct fm_menu_node *FM_MenuStock_choiceLayout(void) { return &choice_layout; }
int FM_MenuStock_prepareChoices(void) { return 0; }
int FM_MenuStock_choiceSetting(unsigned int index) { return index < 10 ? 0x1056 + (int)index : -1; }
void FM_MenuStock_fitChoice(struct fm_menu_shadow_choice *choice) { (void)choice; }
void FM_MenuStock_setListView(const struct fm_menu_node *list, struct fm_menu_node *view)
{
    (void)list;
    (void)view;
}
void FM_MenuStock_setChoices(struct fm_menu_node *list,
                             struct fm_menu_shadow_choice *choices, unsigned int count)
{
    (void)list;
    (void)choices;
    (void)count;
}

static uint16_t names[ROWS][3], option_text[ROWS][OPTIONS][3];
static const uint16_t *options[ROWS][OPTIONS];
static unsigned int values[ROWS];
static int current(unsigned int row) { return (int)values[row]; }
static int apply(unsigned int row, unsigned int index)
{
    values[row] = index;
    return 1;
}

FM_CHOICE_LIST_STORAGE(storage, ROWS, ROWS * OPTIONS, LISTS);
FM_CHOICE_LIST_STORAGE(second_storage, 4, 36, 1);
static struct fm_choice_row rows[ROWS];
static const uint16_t *const list_names[LISTS] = {u"FIRST", u"SECOND", u"THIRD"};
/* Which option each detail position shows. */
static unsigned int order[ROWS][OPTIONS];

/* A list as stock sees it, with the storage row of its first entry. */
struct list {
    const struct fm_menu_node *node;
    const struct fm_choice_list_storage *storage;
    unsigned int first, row, count;
    const uint16_t *name;
};
static struct list lists[LISTS];

static void describe(unsigned int total, unsigned int first_count, unsigned int count)
{
    for (unsigned int row = 0; row < total; ++row) {
        names[row][0] = (uint16_t)('A' + row);
        for (unsigned int i = 0; i < OPTIONS; ++i) {
            option_text[row][i][0] = (uint16_t)('a' + row);
            option_text[row][i][1] = (uint16_t)('0' + i);
            options[row][i] = option_text[row][i];
            order[row][i] = i;
        }
        rows[row] = (struct fm_choice_row){names[row], row ? count : first_count, options[row],
                                           row, current, apply, 0};
    }
}

static int attach(unsigned int list_count, unsigned int per_list)
{
    struct fm_choice_group groups[LISTS];
    for (unsigned int i = 0; i < list_count; ++i)
        groups[i] = (struct fm_choice_group){list_names[i], rows + i * per_list, per_list};
    if (FM_ChoiceList_attachGroups(&storage, groups, list_count))
        return -1;
    for (unsigned int i = 0; i < list_count; ++i)
        lists[i] = (struct list){page.children[1 + i].child, &storage, i * per_list, i * per_list,
                                 per_list, list_names[i]};
    return 0;
}

static const uint16_t *read_text(uint32_t id)
{
    assert(id >= FIRST && id - FIRST < FM_UilibText_count);
    return FM_UilibText_get(id, 0);
}

static struct fm_menu_shadow_choice *choice_of(const struct list *list, unsigned int i)
{
    return &list->storage->choices[list->first + i];
}

typedef uint32_t record[FM_MENU_RECORD_BYTES / 4];

static const record *records_of(const struct list *list, unsigned int i)
{
    return (const void *)choice_of(list, i)->node.records;
}

/* The setting reads stock makes while cursor is its node: only a choice of
 * the page under the cursor answers, as in the choice binding. */
static void read_settings(const struct fm_menu_node *cursor)
{
    for (unsigned int l = 0; l < LISTS && lists[l].node; ++l)
        for (unsigned int i = 0; i < lists[l].count; ++i) {
            const struct fm_menu_shadow_choice *choice = choice_of(&lists[l], i);
            if (cursor == choice->node.parent || cursor == &choice->node)
                assert(FM_MenuShadow_choiceShown(choice, cursor) == (int)values[lists[l].row + i]);
        }
}

/* A full list draw with the values stock holds for its rows. */
static void draw_list(const struct list *list, const unsigned int *shown)
{
    const record *captions = (const void *)list->node->records;
    assert(read_text(captions[0][0]) == list->name);
    for (unsigned int i = 0; i < list->count; ++i) {
        const unsigned int row = list->row + i;
        assert(read_text(captions[i][4]) == names[row]);
        assert(read_text(records_of(list, i)[shown[i]][2]) == options[row][order[row][shown[i]]]);
    }
}

static void draw_detail(const struct list *list, unsigned int i)
{
    const unsigned int row = list->row + i;
    const record *records = records_of(list, i);
    assert(read_text(records[0][0]) == names[row]);
    for (unsigned int j = 0; j < choice_of(list, i)->count; ++j)
        assert(read_text(records[j][4]) == options[row][order[row][j]]);
}

static void walk(const struct list *list)
{
    unsigned int shown[ROWS];
    read_settings(&page); /* on the FUJIMOD page nothing is filled */
    read_settings(list->node);
    memcpy(shown, &values[list->row], list->count * sizeof *shown);
    draw_list(list, shown);
    for (unsigned int i = 0; i < list->count; ++i) {
        const struct fm_menu_node *detail = &choice_of(list, i)->node;
        for (unsigned int option = 0; option < choice_of(list, i)->count; ++option) {
            read_settings(detail);
            draw_list(list, shown); /* late */
            draw_detail(list, i);
            read_settings(detail); /* the highlight moves */
            draw_detail(list, i);
            /* OK */
            assert(FM_MenuShadow_choiceCommit(choice_of(list, i), option));
            draw_detail(list, i);
            read_settings(list->node);
            draw_detail(list, i); /* late */
            shown[i] = option;
            draw_list(list, shown);
            /* Enter again and go Back. */
            read_settings(detail);
            draw_list(list, shown);
            draw_detail(list, i);
            draw_detail(list, i);
            read_settings(list->node);
            draw_list(list, shown);
        }
    }
}

static void walk_all(unsigned int count)
{
    for (unsigned int i = 0; i < count; ++i)
        walk(&lists[i]);
    walk(&lists[0]);
}

int main(int argc, char **argv)
{
    static uint32_t built[ROWS * (OPTIONS + 1)][FM_MENU_RECORD_BYTES / 4];
    assert(argc == 2);
    const char *mode = argv[1];
    if (!strcmp(mode, "walk")) {
        describe(12, 9, 9);
        assert(!attach(3, 4));
        /* Title, version, three list captions, the detail title and nine shared IDs. */
        assert(FM_UilibText_count == 15);
        assert(!memcmp(read_text(initial_records[0][0]), u"FUJIMOD", sizeof u"FUJIMOD"));
        assert(!memcmp(read_text(initial_records[0][4]), u"FUJIMOD 0.0.1", sizeof u"FUJIMOD 0.0.1"));
        memcpy(built, storage_option_records, sizeof storage_option_records);
        walk_all(3);
        /* Drawing and choosing never rewrite a record. */
        assert(!memcmp(built, storage_option_records, sizeof storage_option_records));
        /* A value changed outside the menu shows on the next list draw. */
        values[0] = 3;
        read_settings(lists[0].node);
        draw_list(&lists[0], values);
    } else if (!strcmp(mode, "unload")) {
        describe(12, 9, 9);
        assert(!attach(3, 4));
        walk_all(3);
        /* TEARDOWN puts stock's getters back, and nothing takes an ID after it. */
        assert(!restored && x70_lifetime_teardown(0) == 0);
        assert(restored == 4 && !FM_UilibText_count && !FM_UilibText_get(FIRST, 0));
        assert(!FM_UilibText_available() && !FM_UilibText_reserve(1) && !FM_UilibText_publish(options[0], 1));
    } else if (!strcmp(mode, "exact")) {
        describe(15, 9, 9);
        assert(!attach(3, 5));
        assert(FM_UilibText_count == CAPACITY);
        walk_all(3);
    } else if (!strcmp(mode, "too-many-rows") || !strcmp(mode, "too-many-options")) {
        const bool rows_over = !strcmp(mode, "too-many-rows");
        describe(rows_over ? 18 : 12, rows_over ? 9 : 11, 9);
        assert(attach(3, rows_over ? 6 : 4) == -1);
        assert(!FM_UilibText_count && !page.children);
    } else if (!strcmp(mode, "retry")) {
        describe(12, 9, 9);
        page_failures = 2;
        assert(attach(3, 4) == -1);
        const unsigned int used = FM_UilibText_count;
        assert(attach(3, 4) == -1 && FM_UilibText_count == used);
        assert(!attach(3, 4) && FM_UilibText_count == used);
        walk_all(3);
    } else if (!strcmp(mode, "grows")) {
        /* A second caller with more rows grows the pool under the first list. */
        describe(6, 7, 3);
        rows[1].count = 7;
        assert(!attach(1, 2));
        const unsigned int used = FM_UilibText_count;
        const struct fm_choice_group group = {list_names[1], rows + 2, 4};
        for (unsigned int i = 2; i < 6; ++i)
            rows[i].context = i;
        assert(!FM_ChoiceList_attachGroups(&second_storage, &group, 1));
        /* One list caption, and the pool grows from seven IDs to eight. */
        assert(used == 11 && FM_UilibText_count == used + 1 + 1);
        lists[1] = (struct list){page.children[2].child, &second_storage, 0, 2, 4, list_names[1]};
        walk_all(2);
    } else if (!strcmp(mode, "computed")) {
        describe(12, 9, 9);
        assert(!attach(3, 4));
        static const unsigned int shorter[] = {4, 2, 0}, longer[] = {8, 7, 6, 5, 4, 3, 2, 1, 0};
        const unsigned int *const slots[] = {shorter, longer, shorter, longer};
        const unsigned int counts[] = {3, 9, 3, 9};
        for (unsigned int step = 0; step < 4; ++step) {
            values[0] = 0;
            FM_ChoiceList_setOptions(&storage, 0, slots[step], counts[step]);
            memcpy(order[0], slots[step], counts[step] * sizeof **order);
            const struct fm_menu_shadow_choice *choice = &storage.choices[0];
            assert(choice->count == counts[step]);
            assert(choice->node.children[counts[step]].key == FM_MENU_END_KEY);
            assert(records_of(&lists[0], 0)[counts[step]][0] == UINT32_MAX);
            walk(&lists[0]);
        }
    } else {
        assert(!strcmp(mode, "large"));
        describe(4, 7, 7);
        assert(!attach(1, 4));
        /* Title, version, one list, 28 options and four rows, all permanent. */
        assert(FM_UilibText_count == 35);
        assert(initial_records[0][0] == FIRST && initial_records[0][4] == FIRST + 1);
        for (unsigned int row = 0; row < 4; ++row) {
            assert(!storage.choices[row].present);
            for (unsigned int i = 0; i < 7; ++i)
                assert(records_of(&lists[0], row)[i][2] == FIRST + 3 + 7 * row + i &&
                       records_of(&lists[0], row)[i][4] == FIRST + 3 + 7 * row + i);
        }
        walk(&lists[0]);
        static const unsigned int slots[] = {4, 2, 0};
        values[0] = 0;
        FM_ChoiceList_setOptions(&storage, 0, slots, 3);
        memcpy(order[0], slots, sizeof slots);
        for (unsigned int i = 0; i < 3; ++i)
            assert(records_of(&lists[0], 0)[i][4] == FIRST + 3 + slots[i]);
        walk(&lists[0]);
        assert(FM_UilibText_count == 35);
    }
    return 0;
}
