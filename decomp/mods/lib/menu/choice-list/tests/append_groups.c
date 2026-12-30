#include <assert.h>

#include "fm_choice_list.h"
#include "fm_fujimod_page.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "fm_uilib_text.h"

static struct fm_menu_node page;
static const struct fm_menu_node choice_layout;
static struct fm_menu_row initial_rows[2];
static uint32_t initial_records[2][FM_MENU_RECORD_BYTES / sizeof(uint32_t)];
static const uint16_t *captions[32];
static unsigned int published_count;

unsigned int FM_UilibText_publish(const uint16_t *const *text, size_t count)
{
    const unsigned int first = published_count + 1;
    assert(published_count + count <= sizeof captions / sizeof captions[0]);
    for (size_t i = 0; i < count; ++i)
        captions[published_count++] = text[i];
    return first;
}

/* This window holds every caption, so no list here is paged. */
unsigned int FM_UilibText_reserve(size_t count) { (void)count; assert(0); return 0; }
void FM_UilibText_set(enum FM_UilibTextSet set, unsigned int id, const uint16_t *text)
{
    (void)set;
    (void)id;
    (void)text;
    assert(0);
}
void FM_UilibText_selects(unsigned int id, enum FM_UilibTextSet set) { (void)id; (void)set; assert(0); }
unsigned int FM_UilibText_find(const uint16_t *text) { (void)text; assert(0); return 0; }
unsigned int FM_UilibText_available(void) { assert(0); return 0; }

int FM_FujimodPage_attachPublished(uint32_t title, uint32_t caption)
{
    initial_rows[0].key = 0x291;
    initial_rows[1].key = FM_MENU_END_KEY;
    initial_records[0][0] = title;
    initial_records[0][4] = caption;
    page.children = initial_rows;
    page.records = (unsigned char *)initial_records;
    return 0;
}

struct fm_menu_node *FM_MenuStock_page(void)
{
    return page.children ? &page : NULL;
}

const struct fm_menu_node *FM_MenuStock_choiceLayout(void) { return &choice_layout; }
void FM_MenuStock_fitChoice(struct fm_menu_shadow_choice *choice) { (void)choice; }
int FM_MenuStock_prepareChoices(void) { return 0; }
int FM_MenuStock_choiceSetting(unsigned int index) { return index < 3 ? 0x1056 + (int)index : -1; }

void FM_MenuStock_setChoices(struct fm_menu_node *list,
                             struct fm_menu_shadow_choice *choices, unsigned int count)
{
    (void)list;
    (void)choices;
    (void)count;
}

static struct { const struct fm_menu_node *list, *view; } views_set[8];
static unsigned int views_count;
void FM_MenuStock_setListView(const struct fm_menu_node *list, struct fm_menu_node *view)
{
    assert(views_count < 8);
    views_set[views_count].list = list;
    views_set[views_count++].view = view;
}

/* A list whose rows open others is read for its values without them: every such row of the view leads to a detail
 * with no rows, and nothing else differs. The list itself keeps its lists for the cursor. */
static void check_views(void)
{
    assert(views_count);
    for (unsigned int i = 0; i < views_count; ++i) {
        const struct fm_menu_node *list = views_set[i].list, *view = views_set[i].view;
        unsigned int opened = 0;
        assert(view != list && view->index == list->index && view->records == list->records);
        for (unsigned int row = 0;; ++row) {
            assert(view->children[row].key == list->children[row].key);
            if (list->children[row].key == FM_MENU_END_KEY)
                break;
            if (view->children[row].child == list->children[row].child)
                continue;
            ++opened;
            assert(list->children[row].child->children[0].key != FM_MENU_END_KEY);
            assert(view->children[row].child->children[0].key == FM_MENU_END_KEY);
        }
        assert(opened);
    }
}

static int current(unsigned int context) { return (int)context; }
static int apply(unsigned int context, unsigned int index) { return context == index; }

int main(void)
{
    static const uint16_t halation[] = u"HALATION";
    static const uint16_t hide_features[] = u"HIDE FEATURES";
    static const uint16_t strength[] = u"STRENGTH";
    static const uint16_t *const strength_options[] = {u"OFF", u"WEAK"};
    static const uint16_t *const visibility_options[] = {u"SHOW", u"HIDE"};
    const struct fm_choice_row strength_row = {strength, 2, strength_options, 0, current, apply, 0};
    static const uint16_t same_name[] = u"HALATION";
    const struct fm_choice_row feature_row = {same_name, 2, visibility_options, 0, current, apply, 0};
    const struct fm_choice_group projection[] = {{halation, &strength_row, 1}};
    FM_CHOICE_LIST_STORAGE(projection_storage, 1, 2, 1);
    FM_CHOICE_LIST_STORAGE(feature_storage, 1, 2, 1);

    assert(FM_ChoiceList_attachGroups(&projection_storage, projection, 1) == 0);
    const uint32_t (*records)[FM_MENU_RECORD_BYTES / sizeof(uint32_t)] = (const void *)page.records;
    const size_t words = sizeof records[0] / sizeof records[0][0];
    for (size_t word = 0; word < words; ++word)
        assert(records[2][word] == UINT32_MAX);

    const unsigned int first_count = published_count;
    assert(FM_ChoiceList_attach(&feature_storage, hide_features, &feature_row, 1) == 0);
    /* Only HIDE FEATURES, SHOW and HIDE need new IDs. */
    assert(published_count == first_count + 3);
    assert(feature_storage.list_records[0][4] == records[1][4]);
    /* Two callers share one ID. The active list identifies the detail. */
    assert(page.children[1].child != page.children[2].child);
    assert(page.children[1].child->children[0].key == 0x1056);
    assert(page.children[2].child->children[0].key == 0x1056);
    assert(page.children[1].child->children[0].child != page.children[2].child->children[0].child);
    assert(records[1][0] == records[0][0] && records[2][0] == records[0][0]);
    assert(captions[records[1][4] - 1] == halation);
    assert(captions[records[2][4] - 1] == hide_features);
    assert(page.children[3].key == FM_MENU_END_KEY);
    for (size_t word = 0; word < words; ++word) {
        if (word != 0 && word != 4)
            assert(records[2][word] == 0);
        assert(records[3][word] == UINT32_MAX);
    }

    /* A page inside a page: the row that opens it, and no row of the FUJIMOD page for it. */
    {
        static const uint16_t film[] = u"FILM EDITOR", curve[] = u"TONE CURVE", shadows[] = u"SHADOWS";
        static const uint16_t base[] = u"BASE";
        const struct fm_choice_row film_rows[] = {
            {base, 2, visibility_options, 0, current, apply, 0},
            {curve, .opens = 2},
        };
        const struct fm_choice_row curve_rows[] = {
            {base, 2, visibility_options, 1, current, apply, 0},
            {shadows, .opens = 3},
            {strength, 2, strength_options, 0, current, apply, 0},
        };
        const struct fm_choice_row shadow_rows[] = {{strength, 2, strength_options, 1, current, apply, 0}};
        struct fm_choice_group tree[] = {{film, film_rows, 2}, {curve, curve_rows, 3}, {shadows, shadow_rows, 1}};
        FM_CHOICE_LIST_STORAGE_NESTED(nested_storage, 6, 14, 3, 2);
        const unsigned int page_end = 3;
        assert(page.children[page_end].key == FM_MENU_END_KEY);
        /* A list opens from one row and after its own, and a link row has nothing else. */
        tree[0].rows = curve_rows;
        assert(FM_ChoiceList_attachGroups(&nested_storage, tree, 3) == -1 && page.children[page_end].key == FM_MENU_END_KEY);
        tree[0].rows = film_rows;
        struct fm_choice_row backwards[] = {{curve, .opens = 1}};
        tree[1].rows = backwards;
        tree[1].count = 1;
        assert(FM_ChoiceList_attachGroups(&nested_storage, tree, 3) == -1);
        tree[1].rows = curve_rows;
        tree[1].count = 3;
        struct fm_choice_row link_with_options[] = {{curve, 2, visibility_options, 0, current, apply, 2}};
        tree[0].rows = link_with_options;
        tree[0].count = 1;
        assert(FM_ChoiceList_attachGroups(&nested_storage, tree, 3) == -1);
        tree[0].rows = film_rows;
        tree[0].count = 2;

        const unsigned int before_lists = published_count;
        assert(FM_ChoiceList_attachGroups(&nested_storage, tree, 3) == 0);
        /* Only the outer list is a row of the page. */
        assert(page.children[page_end].child == &nested_storage.lists[0]);
        assert(page.children[page_end + 1].key == FM_MENU_END_KEY);
        assert(nested_storage.lists[0].parent == &page);
        assert(nested_storage.lists[1].parent == &nested_storage.lists[0]);
        assert(nested_storage.lists[2].parent == &nested_storage.lists[1]);
        /* The outer list: a choice row, then the row that opens TONE CURVE. */
        assert(nested_storage.lists[0].children[0].child == &nested_storage.choices[0].node);
        assert(nested_storage.lists[0].children[1].child == &nested_storage.lists[1]);
        assert(nested_storage.lists[0].children[1].key != nested_storage.lists[0].children[0].key);
        assert(nested_storage.lists[1].children[1].child == &nested_storage.lists[2]);
        assert(nested_storage.lists[2].children[0].child == &nested_storage.choices[5].node);
        assert(nested_storage.lists[2].children[1].key == FM_MENU_END_KEY);
        /* Every row keeps its place in the list's choices, so a lookup by position finds it: a link row's choice has no options. */
        assert(nested_storage.choices[1].count == 0 && nested_storage.choices[1].node.parent == &nested_storage.lists[0]);
        assert(nested_storage.choices[1].node.children[0].key == FM_MENU_END_KEY);
        assert(nested_storage.choices[3].count == 0 && nested_storage.choices[4].count == 2);
        check_views();
        /* The row that opens a list names it with the caption of the list itself: one text id. */
        assert(nested_storage.list_records[1][4] == nested_storage.list_records[3][0]);
        assert(published_count > before_lists);
    }
    /* Fill the remaining slots, reusing the setting ID through the last
     * list. An extra attachment must leave the page and text table intact. */
    enum { EXTRA = 13, PAGE_END = 1 + 3 + EXTRA };
    FM_CHOICE_LIST_STORAGE(extra, EXTRA, 2 * EXTRA, EXTRA);
    struct fm_choice_row rows[EXTRA];
    struct fm_choice_group groups[EXTRA];
    for (unsigned int i = 0; i < EXTRA; ++i) {
        rows[i] = feature_row;
        rows[i].context = i % 2;
        groups[i] = (struct fm_choice_group){hide_features, &rows[i], 1};
    }
    /* One long detail borrows a slot from a short one. Reject an
     * overfull pool before publishing any of its captions. */
    const uint16_t *const three[] = {u"LOW", u"MEDIUM", u"HIGH"};
    rows[0].options = three;
    rows[0].count = 3;
    unsigned int before = published_count;
    assert(FM_ChoiceList_attachGroups(&extra, groups, EXTRA) == -1 && published_count == before);
    rows[2].count = 1;
    rows[1].label = u"STRENGTH";
    rows[2].label = u"WEAK";
    assert(FM_ChoiceList_attachGroups(&extra, groups, EXTRA) == 0);
    assert(extra.list_records[2][4] == projection_storage.list_records[0][4]);
    /* A row must never borrow an option's potentially mutable caption. */
    assert(extra.list_records[4][4] != projection_storage.option_records[1][2]);
    assert(extra.choices[0].node.children[2].key == 2);
    assert(extra.choices[0].node.children[3].key == FM_MENU_END_KEY);
    assert(extra.choices[2].node.children[0].key == 0);
    assert(extra.choices[2].node.children[1].key == FM_MENU_END_KEY);
    assert(extra.choices[3].node.children[1].key == 1);
    const unsigned int published = published_count;
    assert(FM_ChoiceList_attach(&feature_storage, hide_features, &feature_row, 1) == -1);
    assert(published_count == published && page.children[PAGE_END].key == FM_MENU_END_KEY);
    for (unsigned int i = 0; i < EXTRA; ++i) {
        const struct fm_menu_node *list = page.children[4 + i].child;
        assert(list->children[0].key == 0x1056);
        assert(list->children[0].child == &extra.choices[i].node);
        assert(FM_MenuShadow_choiceCommit(&extra.choices[i], i % 2));
        assert(!FM_MenuShadow_choiceCommit(&extra.choices[i], 1 - i % 2));
    }
    for (size_t word = 0; word < words; ++word)
        assert(records[PAGE_END][word] == UINT32_MAX);
    return 0;
}
