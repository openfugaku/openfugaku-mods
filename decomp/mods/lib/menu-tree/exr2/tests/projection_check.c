/* The records the build writes for stock's menus read everything from
 * their node of the menu tree and act through its action. */
#include "fake_providers.h"
#include "fm_mod_menu.h"
#include "fm_projection.h"
#include "utest.h"

#include <string.h>

enum { ROOT = 100, LEVEL, RUN, FRAMES, GONE, HELD };
enum { LEVEL_ACTION = 200, RUN_ACTION, HELD_ACTION };
/* A list computed while the camera runs: five places reserved, three items.
 * Each item's id is the list's number with the item's handle, as the tree
 * names a computed row. */
enum { LIST = 300 };
enum { ONE = 1 << 16 | LIST, TWO = 2 << 16 | LIST, THREE = 3 << 16 | LIST, FOUR = 4 << 16 | LIST,
       FIVE = 5 << 16 | LIST };
enum { ROW_ACTION = 210, OTHER_ACTION, RUN_ACTION_2 };

static struct FM_FakeActionProvider actions;
static struct FM_FakeMenuProvider menu;
static struct FM_FakeAction *level_action, *other_action;
static struct FM_FakeNode *list;
static struct FM_FakeNode *frames_node;
static int registered;

static const struct x70_menu_item level = {.tree_node = LEVEL};
static const struct x70_menu_item run = {.tree_node = RUN};
static const struct x70_menu_item frames = {.tree_node = FRAMES};
static const struct x70_menu_item gone = {.tree_node = GONE};
static const struct x70_menu_item held = {.tree_node = HELD};
static const struct x70_menu_item hand_written = {.label = "HAND WRITTEN"};

/* The five records the build writes for a ROWS with LIMIT(5, 2): the list's
 * place in the page is `context`, plus one, and the list is `tree_node`. */
#define LIST_ROW(index) {.tree_node = LIST, .context = (index) + 1, \
    .label_text = FM_Projection_labelText, .visible = FM_Projection_visible, \
    .value_text = FM_Projection_valueText, .activate = FM_Projection_activate, \
    .dynamic_choices = &FM_Projection_choices, .choice_capacity = 2}
static const struct x70_menu_item list_rows[] = {
    LIST_ROW(0), LIST_ROW(1), LIST_ROW(2), LIST_ROW(3), LIST_ROW(4)};

/* A list whose second item is a page: LIMIT(2, 2, 2) reserves two records at
 * each place and one page of two rows that both places open. */
enum { PAGES = 400 };
enum { PLAIN = 1 << 16 | PAGES, FOLDER = 2 << 16 | PAGES, INNER = 3 << 16 | PAGES, SUBFOLDER = 4 << 16 | PAGES };
static const struct x70_menu_item shared_page = {.tree_node = PAGES};
#define PAGES_ROW(place) .tree_node = PAGES, .context = (place) + 1
static const struct x70_menu_item page_rows[2] = {
    {.tree_node = PAGES, .context = FM_PROJECTION_PAGE_ROW(0), .parent_item = &shared_page,
     .dynamic_choices = &FM_Projection_choices, .choice_capacity = 2},
    {.tree_node = PAGES, .context = FM_PROJECTION_PAGE_ROW(1), .parent_item = &shared_page,
     .dynamic_choices = &FM_Projection_choices, .choice_capacity = 2, .choice_values = &page_rows[0]}};
static const struct x70_menu_item pages_rows[2] = {
    {PAGES_ROW(0), .dynamic_choices = &FM_Projection_choices, .choice_capacity = 2},
    {PAGES_ROW(1), .dynamic_choices = &FM_Projection_choices, .choice_capacity = 2,
     .choice_values = &pages_rows[0]}};
static const struct x70_menu_item openers[2] = {
    {PAGES_ROW(0), .open_page = &shared_page}, {PAGES_ROW(1), .open_page = &shared_page}};

/* A list without values, LIMIT(2, 1, 2), has one record at each place. */
static const struct x70_menu_item lone_rows[2] = {
    {PAGES_ROW(0), .open_page = &shared_page, .activate = FM_Projection_activate},
    {PAGES_ROW(1), .open_page = &shared_page, .activate = FM_Projection_activate}};

/* What stock's menu has open. */
static const struct x70_menu_item *page_opener, *active_item;
static int refreshes;
const struct x70_menu_item *x70_menu_page_opener(void) { return page_opener; }
const struct x70_menu_item *x70_menu_internal_active_item(void) { return active_item; }
void x70_menu_refresh(void) { ++refreshes; }

/* The build's table of the records it wrote, in the order of their nodes. */
const struct x70_menu_item *const FM_projectionRecords[] = {
    &level, &run, &list_rows[0], &list_rows[1], &list_rows[2], &list_rows[3],
    &list_rows[4], 0};
const uint16_t FM_projectionRecordCount = 7;

/* lib/menu and the stock provider, which this check does not link. */
struct x70_menu_node *x70_menu_item_node(const struct x70_menu_item *item)
{ (void)item; return 0; }
const struct x70_menu_item *x70_menu_row_item(const struct x70_menu_node *node, unsigned int row)
{ (void)node; (void)row; return 0; }
static struct FM_FakeNode *add(FM_MenuId id, enum FM_MenuKind kind, FM_ActionId action)
{
    struct FM_FakeNode *node = FM_FakeMenuProvider_add(&menu, id, ROOT);
    node->node.kind = kind;
    node->node.action = action;
    return node;
}

static int setup(void)
{
    const FM_MenuId rows[] = {LEVEL, RUN, FRAMES, GONE, HELD};
    struct FM_FakeAction *action;
    struct FM_FakeNode *root;
    FM_FakeActionProvider_init(&actions);
    FM_FakeMenuProvider_init(&menu);
    root = FM_FakeMenuProvider_add(&menu, ROOT, FM_MENU_NONE);
    FM_FakeMenuProvider_setChildren(&menu, root, rows, 5);
    FM_Fake_text(&add(LEVEL, FM_MenuKind_VALUE, LEVEL_ACTION)->node.value, "MEDIUM");
    FM_Fake_text(&add(RUN, FM_MenuKind_COMMAND, RUN_ACTION)->node.value, "RUNNING");
    struct FM_FakeNode *frames_row = add(FRAMES, FM_MenuKind_INFO, FM_ACTION_NONE);
    FM_Fake_text(&frames_row->node.value, "36");
    frames_row->node.icon.kind = FM_IconKind_GLYPH;
    frames_row->node.icon.value = 0x21u;
    frames_node = frames_row;
    add(GONE, FM_MenuKind_VALUE, LEVEL_ACTION)->node.status = FM_MenuStatus_HIDDEN;
    add(HELD, FM_MenuKind_VALUE, HELD_ACTION);
    action = FM_FakeActionProvider_add(&actions, LEVEL_ACTION);
    action->action.current = 20;
    FM_FakeActionProvider_addOption(&actions, action, 10, "LOW", true);
    FM_FakeActionProvider_addOption(&actions, action, 20, "MEDIUM", true);
    FM_FakeActionProvider_addOption(&actions, action, 30, "HIGH", false);
    level_action = action;
    FM_FakeActionProvider_add(&actions, RUN_ACTION)->action.kind = FM_ActionKind_COMMAND;
    FM_FakeActionProvider_add(&actions, HELD_ACTION)->action.enabled = false;
    {
        const FM_MenuId children[] = {ONE, TWO, THREE, FOUR, FIVE};
        FM_Fake_text(&add(ONE, FM_MenuKind_VALUE, ROW_ACTION)->node.label, "ONE");
        FM_Fake_text(&add(TWO, FM_MenuKind_VALUE, OTHER_ACTION)->node.label, "TWO");
        FM_Fake_text(&add(THREE, FM_MenuKind_COMMAND, RUN_ACTION_2)->node.label, "THREE");
        FM_Fake_text(&add(FOUR, FM_MenuKind_INFO, FM_ACTION_NONE)->node.label, "FOUR");
        FM_Fake_text(&add(FIVE, FM_MenuKind_INFO, FM_ACTION_NONE)->node.label, "FIVE");
        list = FM_FakeMenuProvider_add(&menu, LIST, ROOT);
        FM_FakeMenuProvider_setChildren(&menu, list, children, 3);
        action = FM_FakeActionProvider_add(&actions, ROW_ACTION);
        action->action.current = 10;
        FM_FakeActionProvider_addOption(&actions, action, 10, "OFF", true);
        FM_FakeActionProvider_addOption(&actions, action, 20, "ON", true);
        other_action = FM_FakeActionProvider_add(&actions, OTHER_ACTION);
        other_action->action.current = 30;
        FM_FakeActionProvider_add(&actions, RUN_ACTION_2)->action.kind = FM_ActionKind_COMMAND;
    }
    /* The registries keep the providers; each test fills them again. */
    if (!registered) {
        if (FM_Action_registerProvider(&actions.provider, 200, 299) != FM_Result_DONE) return 0;
        FM_MenuBody_publish();
        registered = 1;
    }
    return 1;
}

static int found_keys;
static int find_key(void *self, FM_ActionId id, uint32_t key)
{
    (void)self;
    ++found_keys;
    return id == LEVEL_ACTION && key == 20 ? 1 : -1;
}

/* Stock asks for the current choice several times for each row it draws. */
UTEST(projection, the_current_choice_is_found_by_the_actions_own_search)
{
    ASSERT_TRUE(setup());
    found_keys = 0;
    actions.provider.optionIndex = find_key;
    EXPECT_EQ(1, FM_Projection_choices.current(&level));
    actions.provider.optionIndex = 0;
    EXPECT_EQ(1, found_keys);
}

UTEST(projection, a_value_lists_and_applies_its_actions_options)
{
    ASSERT_TRUE(setup());
    EXPECT_EQ(3u, FM_Projection_choices.count(&level));
    EXPECT_STREQ("LOW", FM_Projection_choices.label(&level, 0));
    EXPECT_STREQ("HIGH", FM_Projection_choices.label(&level, 2));
    /* The current choice is a place in the list, not the option's key. */
    EXPECT_EQ(1, FM_Projection_choices.current(&level));
    EXPECT_TRUE(FM_Projection_choices.allowed(&level, 0));
    EXPECT_FALSE(FM_Projection_choices.allowed(&level, 2));
    FM_Projection_choices.apply(&level, 0);
    EXPECT_EQ(1, actions.apply_count);
    EXPECT_EQ((FM_ActionId)LEVEL_ACTION, actions.last_apply_id);
    EXPECT_EQ(10u, actions.last_apply_key);
}

UTEST(projection, a_command_applies_its_action)
{
    ASSERT_TRUE(setup());
    EXPECT_EQ(0, FM_Projection_activate(&run, 0));
    EXPECT_EQ(1, actions.apply_count);
    EXPECT_EQ((FM_ActionId)RUN_ACTION, actions.last_apply_id);
    EXPECT_EQ(FM_ACTION_NONE, actions.last_apply_key);
}

UTEST(projection, status_and_text_come_from_the_node)
{
    ASSERT_TRUE(setup());
    /* A value's own short text is its node's value, like an INFO row's. */
    EXPECT_STREQ("MEDIUM", FM_Projection_valueText(&level));
    EXPECT_STREQ("36", FM_Projection_valueText(&frames));
    /* A command's row text comes from the same place. */
    EXPECT_STREQ("RUNNING", FM_Projection_valueText(&run));
    EXPECT_TRUE(FM_Projection_visible(&level));
    EXPECT_FALSE(FM_Projection_visible(&gone));
    EXPECT_FALSE(FM_Projection_disabled(&level));
    EXPECT_TRUE(FM_Projection_disabled(&held));
    /* A disabled action's options cannot be chosen. */
    EXPECT_EQ(0u, FM_Projection_choices.count(&held));
    /* A node's record is found by the node; a node with none has none. */
    EXPECT_TRUE(FM_Projection_record(LEVEL) == &level);
    EXPECT_TRUE(FM_Projection_record(FRAMES) == 0);
    /* A record with no node is not the projection's. */
    EXPECT_EQ(0u, FM_Projection_choices.count(&hand_written));
    EXPECT_FALSE(FM_Projection_visible(&hand_written));
}

UTEST(projection, stock_stages_a_choice_by_previewing_it)
{
    ASSERT_TRUE(setup());
    /* Stock's popup moved to a choice: the action shows that option. */
    FM_Projection_staged(&level, 0);
    EXPECT_EQ(1, actions.preview_count);
    EXPECT_EQ((FM_ActionId)LEVEL_ACTION, actions.last_preview_id);
    EXPECT_EQ(10u, actions.last_preview_key);
    FM_Projection_staged(&level, 1);
    EXPECT_EQ(2, actions.preview_count);
    EXPECT_EQ(20u, actions.last_preview_key);
    /* The blank record stock opens the popup with shows no option. */
    FM_Projection_staged(&level, -1);
    EXPECT_EQ(3, actions.preview_count);
    EXPECT_EQ(FM_ACTION_NONE, actions.last_preview_key);
    /* Closing without a commit gives the committed value back. */
    FM_Projection_discarded(&level, 1);
    EXPECT_EQ(4, actions.preview_count);
    EXPECT_EQ(FM_ACTION_NONE, actions.last_preview_key);
    /* A commit still applies the choice through the action. */
    FM_Projection_choices.apply(&level, 0);
    EXPECT_EQ(1, actions.apply_count);
    EXPECT_EQ(10u, actions.last_apply_key);
    /* A record with no action is not previewed. */
    FM_Projection_staged(&hand_written, 0);
    FM_Projection_discarded(&hand_written, 0);
    EXPECT_EQ(4, actions.preview_count);
}

/* The record's choice_resource_fn returns the resource's address as the id
 * stock holds; this reads the resource itself. */
const struct x70_text_resource *FM_Projection_choiceArtwork(const struct x70_menu_item *item,
                                                            unsigned int index);

/* lib/menu closes stock's menu, or says the camera cannot leave it now. */
static int close_refused, closes;
int x70_menu_close(void)
{
    if (close_refused) return -1;
    ++closes;
    return 0;
}

UTEST(projection, a_command_closes_the_menu_or_hears_that_it_cannot)
{
    closes = 0;
    close_refused = 0;
    EXPECT_EQ(FM_Result_DONE, FM_Menu_close());
    EXPECT_EQ(1, closes);
    close_refused = 1;
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_close());
    EXPECT_EQ(1, closes);
    close_refused = 0;
}

/* lib/resources resolves a caption named by resource; these options carry
 * their own text. */
const char *x70_resource_caption(unsigned int resource, int omit_icon)
{
    (void)resource; (void)omit_icon;
    return 0;
}

UTEST(projection, a_choice_shows_its_options_artwork)
{
    const struct x70_text_resource *artwork;
    ASSERT_TRUE(setup());
    /* An option with no artwork leaves the choice to stock's own drawing. */
    EXPECT_EQ(0u, FM_Projection_choiceResource(&level, 0));
    EXPECT_TRUE(FM_Projection_choiceArtwork(&level, 0) == 0);
    level_action->options[1].artwork.kind = FM_IconKind_ARTWORK;
    level_action->options[1].artwork.value = 0x895;
    artwork = FM_Projection_choiceArtwork(&level, 1);
    ASSERT_TRUE(artwork != 0);
    EXPECT_EQ(X70_TEXT_RESOURCE_MAGIC, artwork->magic);
    EXPECT_EQ(0x895u, artwork->icon);
    EXPECT_EQ(49, artwork->indent);
    EXPECT_STREQ("MEDIUM", artwork->text_fn(artwork));
    /* The record's function is nonzero for that choice, and stays the same
     * because stock holds the address it returned. */
    EXPECT_TRUE(FM_Projection_choiceResource(&level, 1) != 0);
    EXPECT_EQ(FM_Projection_choiceResource(&level, 1),
              FM_Projection_choiceResource(&level, 1));
    EXPECT_TRUE(artwork == FM_Projection_choiceArtwork(&level, 1));
    /* Another choice shown beside it has a resource of its own. */
    level_action->options[2].artwork.kind = FM_IconKind_ARTWORK;
    level_action->options[2].artwork.value = 0x896;
    EXPECT_TRUE(FM_Projection_choiceArtwork(&level, 2) != artwork);
    EXPECT_EQ(0x896u, FM_Projection_choiceArtwork(&level, 2)->icon);
    EXPECT_EQ(0x895u, FM_Projection_choiceArtwork(&level, 1)->icon);
    /* A choice past the action's options has no artwork. */
    EXPECT_EQ(0u, FM_Projection_choiceResource(&level, 3));
}

UTEST(projection, q_artwork_is_read_through_the_action_id)
{
    struct FM_ActionOption option;
    ASSERT_TRUE(setup());
    level_action->options[1].artwork = (struct FM_Icon){FM_IconKind_ARTWORK, 0x895};
    level_action->options[1].q_artwork = (struct FM_Icon){FM_IconKind_ARTWORK, 0x897};
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(LEVEL_ACTION, 1, &option));
    EXPECT_EQ(FM_IconKind_ARTWORK, option.q_artwork.kind);
    EXPECT_EQ(0x897u, option.q_artwork.value);
    EXPECT_TRUE(option.artwork.value != option.q_artwork.value);
    level_action->options[1].q_artwork.kind = FM_IconKind_NONE;
    ASSERT_EQ(FM_Result_DONE, FM_Action_getOption(LEVEL_ACTION, 1, &option));
    EXPECT_EQ(FM_IconKind_NONE, option.q_artwork.kind); /* no caption or menu-art fallback */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_getOption(LEVEL_ACTION, 3, &option));
}

UTEST(projection, a_projected_row_reads_its_nodes_icon)
{
    ASSERT_TRUE(setup());
    EXPECT_EQ(0x21u, FM_Projection_iconResource(&frames));
    EXPECT_EQ(0u, FM_Projection_iconResource(&hand_written));
}

UTEST(projection, a_computed_list_lists_the_rows_it_has)
{
    const FM_MenuId four[] = {ONE, TWO, THREE, FOUR};
    ASSERT_TRUE(setup());
    /* Five places are reserved; the list has three items, so the fourth and
     * fifth records have no row to show. */
    EXPECT_EQ(5u, sizeof list_rows / sizeof list_rows[0]);
    EXPECT_TRUE(FM_Projection_visible(&list_rows[0]));
    EXPECT_TRUE(FM_Projection_visible(&list_rows[1]));
    EXPECT_TRUE(FM_Projection_visible(&list_rows[2]));
    EXPECT_STREQ("ONE", FM_Projection_labelText(&list_rows[0]));
    EXPECT_STREQ("TWO", FM_Projection_labelText(&list_rows[1]));
    EXPECT_STREQ("THREE", FM_Projection_labelText(&list_rows[2]));
    EXPECT_FALSE(FM_Projection_visible(&list_rows[3]));
    EXPECT_FALSE(FM_Projection_visible(&list_rows[4]));
    EXPECT_STREQ("", FM_Projection_labelText(&list_rows[3]));
    /* Each record is found by the node it stands for. */
    EXPECT_TRUE(FM_Projection_record(ONE) == &list_rows[0]);
    EXPECT_TRUE(FM_Projection_record(THREE) == &list_rows[2]);
    EXPECT_TRUE(FM_Projection_record(FOUR) == 0);
    /* The list grows: the fourth record now stands for the fourth item. */
    FM_FakeMenuProvider_setChildren(&menu, list, four, 4);
    EXPECT_TRUE(FM_Projection_visible(&list_rows[3]));
    EXPECT_STREQ("FOUR", FM_Projection_labelText(&list_rows[3]));
    EXPECT_FALSE(FM_Projection_visible(&list_rows[4]));
    EXPECT_TRUE(FM_Projection_record(FOUR) == &list_rows[3]);
}

UTEST(projection, a_computed_row_acts_through_its_items_action)
{
    ASSERT_TRUE(setup());
    /* A value row opens its chooser: OK does not run anything in place. */
    EXPECT_EQ(-1, FM_Projection_activate(&list_rows[0], 0));
    EXPECT_EQ(0, actions.apply_count);
    EXPECT_EQ(2u, FM_Projection_choices.count(&list_rows[0]));
    /* The value is the option the item's action holds. */
    EXPECT_EQ(0, FM_Projection_choices.current(&list_rows[0]));
    FM_Projection_choices.apply(&list_rows[0], 1);
    EXPECT_EQ(1, actions.apply_count);
    EXPECT_EQ((FM_ActionId)ROW_ACTION, actions.last_apply_id);
    EXPECT_EQ(20u, actions.last_apply_key);
    /* A command row runs its own item's action in place. */
    EXPECT_EQ(0, FM_Projection_activate(&list_rows[2], 0));
    EXPECT_EQ(2, actions.apply_count);
    EXPECT_EQ((FM_ActionId)RUN_ACTION_2, actions.last_apply_id);
    EXPECT_EQ(FM_ACTION_NONE, actions.last_apply_key);
}

UTEST(projection, a_computed_page_opens_the_lists_shared_page)
{
    const FM_MenuId places[] = {PLAIN, FOLDER}, inside[] = {INNER, SUBFOLDER};
    ASSERT_TRUE(setup());
    FM_FakeMenuProvider_setChildren(&menu, FM_FakeMenuProvider_add(&menu, PAGES, ROOT), places, 2);
    FM_Fake_text(&add(PLAIN, FM_MenuKind_VALUE, ROW_ACTION)->node.label, "PLAIN");
    struct FM_FakeNode *folder = add(FOLDER, FM_MenuKind_PAGE, FM_ACTION_NONE);
    FM_Fake_text(&folder->node.label, "FOLDER");
    FM_FakeMenuProvider_setChildren(&menu, folder, inside, 2);
    FM_Fake_text(&add(INNER, FM_MenuKind_VALUE, OTHER_ACTION)->node.label, "INNER");
    add(SUBFOLDER, FM_MenuKind_PAGE, FM_ACTION_NONE);
    page_opener = active_item = 0;

    /* One of a place's two records shows, by what the row is. */
    EXPECT_TRUE(FM_Projection_visible(&pages_rows[0]) && !FM_Projection_visible(&openers[0]));
    EXPECT_TRUE(!FM_Projection_visible(&pages_rows[1]) && FM_Projection_visible(&openers[1]));
    /* The one record of a list without values runs a command and descends into a page. */
    EXPECT_TRUE(FM_Projection_visible(&lone_rows[0]) && FM_Projection_visible(&lone_rows[1]));
    EXPECT_EQ(-1, FM_Projection_activate(&lone_rows[1], 0x10));
    /* The page lists nothing until a row opens it. */
    EXPECT_FALSE(FM_Projection_visible(&page_rows[0]));
    EXPECT_EQ(0u, FM_Projection_choices.count(&page_rows[0]));
    EXPECT_STREQ("", FM_Projection_pageTitle(&shared_page));

    page_opener = &openers[1];
    EXPECT_STREQ("FOLDER", FM_Projection_pageTitle(&shared_page));
    EXPECT_TRUE(FM_Projection_visible(&page_rows[0]));
    EXPECT_STREQ("INNER", FM_Projection_labelText(&page_rows[0]));
    /* A page inside the page has no records to show its rows. */
    EXPECT_FALSE(FM_Projection_visible(&page_rows[1]));
    /* A row that opens nothing leaves the page empty. */
    page_opener = &openers[0];
    EXPECT_FALSE(FM_Projection_visible(&page_rows[0]));
    page_opener = &openers[1];

    /* The popup open now is the one the shared choice storage answers for. */
    other_action->action.current = 7;
    FM_FakeActionProvider_addOption(&actions, other_action, 7, "INNER OPTION", true);
    EXPECT_STREQ("INNER OPTION", FM_Projection_valueText(&page_rows[0]));
    FM_Fake_text(&folder->node.label, "FOLDER");
    folder->node.kind = FM_MenuKind_VALUE;
    folder->node.action = OTHER_ACTION;
    EXPECT_STREQ("OFF", FM_Projection_choices.label(&pages_rows[0], 0));
    active_item = &pages_rows[1];
    EXPECT_STREQ("INNER OPTION", FM_Projection_choices.label(&pages_rows[0], 0));
    EXPECT_FALSE(FM_Projection_choices.allowed(&pages_rows[0], 1));
    active_item = 0;
    EXPECT_TRUE(FM_Projection_choices.allowed(&pages_rows[0], 1));

    /* A choice on the page can change its rows; one on the list cannot. */
    refreshes = 0;
    FM_Projection_choices.commit(&pages_rows[0], 0);
    EXPECT_EQ(0, refreshes);
    FM_Projection_choices.commit(&page_rows[0], 0);
    EXPECT_EQ(1, refreshes);
    page_opener = 0;
}

UTEST(projection, a_value_names_each_option_and_shows_the_artwork_its_text_names)
{
    ASSERT_TRUE(setup());
    /* An option that gives its own name keeps it for saved settings. */
    level_action->options[0].name = "low";
    EXPECT_STREQ("low", FM_Projection_choiceName(&level, 0));
    /* One that gives none is known by its caption, never by nothing. */
    EXPECT_STREQ("MEDIUM", FM_Projection_choiceName(&level, 1));
    /* Past the options there is no name. */
    EXPECT_TRUE(FM_Projection_choiceName(&level, 3) == 0);
    EXPECT_TRUE(FM_Projection_choiceName(&hand_written, 0) == 0);
    /* A row whose text function names artwork shows that and no text. */
    EXPECT_EQ(0u, FM_Projection_valueResource(&frames));
    frames_node->node.value.resource = 0x895;
    frames_node->node.value.utf8[0] = 0;
    EXPECT_EQ(0x895u, FM_Projection_valueResource(&frames));
    EXPECT_STREQ("", FM_Projection_valueText(&frames));
    frames_node->node.value.resource = 0;
    level_action->options[0].name = 0;
}

UTEST(projection, a_command_action_id_applies_and_a_disabled_id_refuses)
{
    struct FM_Action action;
    ASSERT_TRUE(setup());
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(RUN_ACTION, &action));
    EXPECT_EQ(FM_ActionKind_COMMAND, action.kind);
    EXPECT_TRUE(action.enabled);
    EXPECT_EQ(FM_Result_DONE, FM_Action_apply(RUN_ACTION, FM_ACTION_NONE));
    EXPECT_EQ(1, actions.apply_count);
    EXPECT_EQ((FM_ActionId)RUN_ACTION, actions.last_apply_id);
    EXPECT_EQ(FM_ACTION_NONE, actions.last_apply_key);
    ASSERT_EQ(FM_Result_DONE, FM_Action_get(HELD_ACTION, &action));
    EXPECT_FALSE(action.enabled);
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(HELD_ACTION, FM_ACTION_NONE));
    EXPECT_EQ(1, actions.apply_count);
    /* Missing/stock-only action IDs cannot run a projected command. */
    EXPECT_EQ(FM_Result_REJECTED, FM_Action_apply(FM_ACTION_NONE, FM_ACTION_NONE));
    EXPECT_EQ(1, actions.apply_count);
}

/* An image without lib/features (this check links none of it) hides nothing:
 * lib/menu's own answer is linked here, and it reads the count as absent. */
UTEST(projection, every_root_is_shown_without_the_features_library)
{
    unsigned int index;
    EXPECT_EQ(FM_Menu_anyFeatureHidden(), 0);
    for (index = 0; index < FM_projectionRecordCount; ++index)
        EXPECT_TRUE(FM_ModMenu_rootShown((FM_MenuId)FM_projectionRecords[index]->tree_node));
}

UTEST_MAIN()
