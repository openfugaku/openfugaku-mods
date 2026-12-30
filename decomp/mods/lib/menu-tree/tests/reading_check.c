/* The published menu tree: root and parent reads, negative
 * indexes, the menu status rule, links, and enter/leave forwarding. */
#include "fake_providers.h"
#include "utest.h"

#include <string.h>

enum {
    ROOT = 100,
    GROUP,
    VALUE_ENABLED,
    VALUE_DISABLED_ACTION,
    COMMAND_DISABLED_ACTION,
    VALUE_HIDDEN,
    LINK,
    INFO,
    VALUE_DISABLED_NODE,
    GROUP_VALUE,
    GROUP_INFO,
};

enum {
    ACTION_ENABLED = 200,
    ACTION_DISABLED,
    ACTION_COMMAND,
};

static struct FM_FakeActionProvider actionProvider;
static struct FM_FakeMenuProvider menuProvider;
static int initialized;

static struct FM_FakeNode *node(struct FM_FakeMenuProvider *fake, FM_MenuId id,
                                FM_MenuId parent, enum FM_MenuKind kind)
{
    struct FM_FakeNode *result = FM_FakeMenuProvider_add(fake, id, parent);

    if (result) result->node.kind = kind;
    return result;
}

static int initialize(void)
{
    struct FM_FakeAction *action;
    struct FM_FakeNode *root;
    struct FM_FakeNode *group;
    struct FM_FakeNode *link;
    struct FM_FakeNode *value;
    FM_MenuId rootChildren[] = {
        GROUP, VALUE_ENABLED, VALUE_DISABLED_ACTION, COMMAND_DISABLED_ACTION,
        VALUE_HIDDEN, LINK, INFO, VALUE_DISABLED_NODE,
    };
    FM_MenuId groupChildren[] = {GROUP_VALUE, GROUP_INFO};

    if (initialized) return 1;
    FM_FakeActionProvider_init(&actionProvider);
    FM_FakeMenuProvider_init(&menuProvider);

    action = FM_FakeActionProvider_add(&actionProvider, ACTION_ENABLED);
    if (!action) return 0;
    action->action.current = 1;
    FM_Fake_text(&action->action.label, "COLOR");
    if (!FM_FakeActionProvider_addOption(&actionProvider, action, 1, "WARM", true) ||
        !FM_FakeActionProvider_addOption(&actionProvider, action, 2, "RED", true))
        return 0;

    action = FM_FakeActionProvider_add(&actionProvider, ACTION_DISABLED);
    if (!action) return 0;
    action->action.enabled = false;
    if (!FM_FakeActionProvider_addOption(&actionProvider, action, 1, "OFF", false))
        return 0;

    action = FM_FakeActionProvider_add(&actionProvider, ACTION_COMMAND);
    if (!action) return 0;
    action->action.kind = FM_ActionKind_COMMAND;

    root = node(&menuProvider, ROOT, FM_MENU_NONE, FM_MenuKind_PAGE);
    group = node(&menuProvider, GROUP, ROOT, FM_MenuKind_GROUP);
    if (!root || !group) return 0;
    FM_Fake_text(&root->node.label, "SET-UP");
    FM_Fake_text(&group->node.label, "BUILD");

    node(&menuProvider, VALUE_ENABLED, ROOT, FM_MenuKind_VALUE)->node.action = ACTION_ENABLED;
    node(&menuProvider, VALUE_DISABLED_ACTION, ROOT, FM_MenuKind_VALUE)->node.action = ACTION_DISABLED;
    node(&menuProvider, COMMAND_DISABLED_ACTION, ROOT, FM_MenuKind_COMMAND)->node.action = ACTION_DISABLED;
    value = node(&menuProvider, VALUE_HIDDEN, ROOT, FM_MenuKind_VALUE);
    if (!value) return 0;
    value->node.action = ACTION_DISABLED;
    value->node.status = FM_MenuStatus_HIDDEN;
    link = node(&menuProvider, LINK, ROOT, FM_MenuKind_LINK);
    link->node.target = VALUE_ENABLED;
    FM_Fake_text(&link->node.label, "SHORTCUT");
    FM_Fake_text(&node(&menuProvider, INFO, ROOT, FM_MenuKind_INFO)->node.label, "VERSION");
    value = node(&menuProvider, VALUE_DISABLED_NODE, ROOT, FM_MenuKind_VALUE);
    if (!value) return 0;
    value->node.action = ACTION_ENABLED;
    value->node.status = FM_MenuStatus_DISABLED;
    node(&menuProvider, GROUP_VALUE, GROUP, FM_MenuKind_VALUE)->node.action = ACTION_ENABLED;
    node(&menuProvider, GROUP_INFO, GROUP, FM_MenuKind_INFO);

    if (!FM_FakeMenuProvider_setChildren(&menuProvider, root, rootChildren, 8) ||
        !FM_FakeMenuProvider_setChildren(&menuProvider, group, groupChildren, 2))
        return 0;
    if (FM_Action_registerProvider(&actionProvider.provider, 200, 299) != FM_Result_DONE) return 0;
    if (FM_Menu_getRootId() != FM_MENU_NONE) return 0;
    const FM_MenuRevision before = FM_Menu_revision();
    FM_MenuBody_publish();
    if (FM_Menu_revision() != before + 1) return 0;
    initialized = 1;
    return 1;
}

UTEST(menu, root_parent_and_negative_indexes)
{
    struct FM_MenuNode read;

    ASSERT_EQ(1, initialize());
    EXPECT_EQ(ROOT, FM_Menu_getRootId());
    EXPECT_EQ(ROOT, FM_Menu_getParentId(VALUE_ENABLED));
    EXPECT_EQ(GROUP, FM_Menu_getParentId(GROUP_VALUE));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getParentId(ROOT));

    EXPECT_EQ(VALUE_DISABLED_NODE, FM_Menu_getChildId(ROOT, -1));
    EXPECT_EQ(GROUP, FM_Menu_getChildId(ROOT, -8));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(ROOT, -9));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(ROOT, 8));
    EXPECT_EQ(GROUP_INFO, FM_Menu_getChildId(GROUP, -1));
    EXPECT_EQ(GROUP_VALUE, FM_Menu_getChildId(GROUP, -2));
    EXPECT_EQ(GROUP_VALUE, FM_Menu_getChildId(GROUP, 0));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(GROUP, 2));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(INFO, 0));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(INFO, -1));

    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(ROOT, -2, &read));
    EXPECT_EQ(INFO, read.id);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(ROOT, 7, &read));
    EXPECT_EQ(VALUE_DISABLED_NODE, read.id);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(GROUP, -1, &read));
    EXPECT_EQ(GROUP_INFO, read.id);
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getChildNode(ROOT, -9, &read));
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getChildNode(ROOT, 8, &read));
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getNode(999, &read));
}

UTEST(menu, rows_read_a_whole_page_in_one_call)
{
    struct FM_MenuRow rows[8];

    ASSERT_EQ(1, initialize());
    ASSERT_EQ(8, FM_Menu_getRows(ROOT, rows, 8));
    EXPECT_EQ(0, rows[0].index);
    EXPECT_EQ(GROUP, rows[0].node.id);
    EXPECT_EQ(FM_MenuKind_GROUP, rows[0].node.kind);
    EXPECT_EQ(3, rows[3].index);
    EXPECT_EQ(COMMAND_DISABLED_ACTION, rows[3].node.id);
    EXPECT_EQ(FM_MenuStatus_DISABLED, rows[3].node.status);
    EXPECT_EQ(4, rows[4].index);
    EXPECT_EQ(VALUE_HIDDEN, rows[4].node.id);
    EXPECT_EQ(FM_MenuStatus_HIDDEN, rows[4].node.status);
    EXPECT_EQ(7, rows[7].index);
    EXPECT_EQ(VALUE_DISABLED_NODE, rows[7].node.id);
    EXPECT_EQ(FM_MenuStatus_DISABLED, rows[7].node.status);
    /* The answer is the whole page or an error, never a short list. */
    EXPECT_EQ(-1, FM_Menu_getRows(ROOT, rows, 7));
    EXPECT_EQ(-1, FM_Menu_getRows(999, rows, 8));
    EXPECT_EQ(-1, FM_Menu_getRows(ROOT, rows, -1));
    ASSERT_EQ(2, FM_Menu_getRows(GROUP, rows, 8));
    EXPECT_EQ(0, rows[0].index);
    EXPECT_EQ(GROUP_VALUE, rows[0].node.id);
    EXPECT_EQ(1, rows[1].index);
    EXPECT_EQ(GROUP_INFO, rows[1].node.id);
}

UTEST(menu, status_rule)
{
    struct FM_MenuNode read;

    ASSERT_EQ(1, initialize());
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(VALUE_ENABLED, &read));
    EXPECT_EQ(FM_MenuStatus_ENABLED, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(VALUE_DISABLED_ACTION, &read));
    EXPECT_EQ(FM_MenuStatus_DISABLED, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(COMMAND_DISABLED_ACTION, &read));
    EXPECT_EQ(FM_MenuStatus_DISABLED, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(VALUE_HIDDEN, &read));
    EXPECT_EQ(FM_MenuStatus_HIDDEN, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(VALUE_DISABLED_NODE, &read));
    EXPECT_EQ(FM_MenuStatus_DISABLED, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(GROUP, &read));
    EXPECT_EQ(FM_MenuStatus_ENABLED, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(INFO, &read));
    EXPECT_EQ(FM_MenuStatus_ENABLED, read.status);

    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(ROOT, 3, &read));
    EXPECT_EQ(COMMAND_DISABLED_ACTION, read.id);
    EXPECT_EQ(FM_MenuStatus_DISABLED, read.status);
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(ROOT, 4, &read));
    EXPECT_EQ(VALUE_HIDDEN, read.id);
    EXPECT_EQ(FM_MenuStatus_HIDDEN, read.status);
}

UTEST(menu, link_node)
{
    struct FM_MenuNode read;

    ASSERT_EQ(1, initialize());
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(LINK, &read));
    EXPECT_EQ(FM_MenuKind_LINK, read.kind);
    EXPECT_EQ(VALUE_ENABLED, read.target);
    EXPECT_EQ(0, strcmp(read.label.utf8, "SHORTCUT"));
    EXPECT_EQ(ROOT, FM_Menu_getParentId(LINK));
    EXPECT_EQ(LINK, FM_Menu_getChildId(ROOT, 5));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getChildNode(ROOT, 5, &read));
    EXPECT_EQ(LINK, read.id);
    EXPECT_EQ(FM_MenuKind_LINK, read.kind);
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getChildNode(LINK, 0, &read));
    ASSERT_EQ(FM_Result_DONE, FM_Menu_getNode(VALUE_ENABLED, &read));
    EXPECT_EQ(FM_MenuKind_VALUE, read.kind);
    EXPECT_EQ(ACTION_ENABLED, read.action);
}

UTEST(menu, enter_and_leave_are_forwarded)
{
    ASSERT_EQ(1, initialize());
    FM_Menu_enter(VALUE_ENABLED);
    EXPECT_EQ(1, menuProvider.enter_count);
    EXPECT_EQ(VALUE_ENABLED, menuProvider.last_enter);
    FM_Menu_leave(VALUE_ENABLED);
    EXPECT_EQ(1, menuProvider.leave_count);
    EXPECT_EQ(VALUE_ENABLED, menuProvider.last_leave);
    FM_Menu_enter(ROOT);
    FM_Menu_enter(GROUP);
    EXPECT_EQ(3, menuProvider.enter_count);
    EXPECT_EQ(GROUP, menuProvider.last_enter);
    FM_Menu_leave(GROUP);
    FM_Menu_leave(ROOT);
    EXPECT_EQ(3, menuProvider.leave_count);
    EXPECT_EQ(ROOT, menuProvider.last_leave);
}

static void applySelected(const struct FM_MenuSelection *selected, void *context)
{
    int *calls = context;
    ++*calls;
    FM_Action_apply(selected->node.action, FM_ACTION_NONE);
}

UTEST(menu, a_stale_live_id_runs_neither_the_previous_nor_replacement_row)
{
    struct FM_MenuNode read;
    struct FM_FakeNode *slot = 0;
    int called = 0;

    ASSERT_EQ(1, initialize());
    const int before = actionProvider.apply_count;
    const FM_MenuRevision original = FM_Menu_revision();
    ASSERT_EQ(FM_MenuRead_OK, FM_Menu_readChild((struct FM_MenuRef){ROOT, original}, 1, &read));
    ASSERT_EQ(VALUE_ENABLED, read.id);
    ASSERT_EQ(ACTION_ENABLED, read.action);
    const struct FM_MenuRef stale = {read.id, original};

    for (int i = 0; i < menuProvider.node_count; ++i)
        if (menuProvider.nodes[i].id == stale.id) slot = &menuProvider.nodes[i];
    ASSERT_TRUE(slot != NULL);
    const struct FM_MenuNode original_node = slot->node;
    slot->node.action = ACTION_COMMAND;
    slot->node.kind = FM_MenuKind_COMMAND;
    FM_Fake_text(&slot->node.label, "REPLACEMENT");
    FM_Menu_advanceRevision();

    EXPECT_EQ(FM_MenuRead_CHANGED, FM_Menu_readRow(stale, &read));
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_dispatch(stale, applySelected, &called));
    EXPECT_EQ(0, called);
    EXPECT_EQ(before, actionProvider.apply_count);

    const struct FM_MenuRef fresh = {stale.id, FM_Menu_revision()};
    ASSERT_EQ(FM_MenuRead_OK, FM_Menu_readRow(fresh, &read));
    EXPECT_EQ(ACTION_COMMAND, read.action);
    EXPECT_STREQ("REPLACEMENT", read.label.utf8);
    EXPECT_EQ(FM_Result_DONE, FM_Menu_dispatch(fresh, applySelected, &called));
    EXPECT_EQ(1, called);
    EXPECT_EQ(before + 1, actionProvider.apply_count);
    EXPECT_EQ(ACTION_COMMAND, actionProvider.last_apply_id);
    slot->node = original_node;
    FM_Menu_advanceRevision();
}

static void readAcrossPublish(FM_MenuId id)
{
    (void)id;
    FM_Menu_advanceRevision();
}

UTEST(menu, a_revision_change_during_target_selection_runs_nothing)
{
    int called = 0;
    struct FM_MenuNode read;

    ASSERT_EQ(1, initialize());
    const int before = actionProvider.apply_count;
    menuProvider.didRead = readAcrossPublish;

    const struct FM_MenuRef ref = {VALUE_ENABLED, FM_Menu_revision()};
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_dispatch(ref, applySelected, &called));
    EXPECT_EQ(0, called);
    EXPECT_EQ(before, actionProvider.apply_count);
    EXPECT_EQ(FM_MenuRead_CHANGED, FM_Menu_readRow(
        (struct FM_MenuRef){VALUE_ENABLED, FM_Menu_revision()}, &read));

    menuProvider.didRead = 0;
    EXPECT_EQ(FM_Result_DONE, FM_Menu_dispatch(
        (struct FM_MenuRef){VALUE_ENABLED, FM_Menu_revision()}, applySelected, &called));
    EXPECT_EQ(1, called);
    EXPECT_EQ(before + 1, actionProvider.apply_count);
}

static int nested_calls;
static enum FM_Result nested_result;

static void readDuringSelection(FM_MenuId id)
{
    if (id == VALUE_ENABLED)
        nested_result = FM_Menu_dispatch((struct FM_MenuRef){GROUP_VALUE, FM_Menu_revision()},
                                         applySelected, &nested_calls);
}

UTEST(menu, a_second_dispatch_cannot_select_inside_target_selection)
{
    int called = 0;
    ASSERT_EQ(1, initialize());
    nested_calls = 0;
    nested_result = FM_Result_DONE;
    menuProvider.didRead = readDuringSelection;

    EXPECT_EQ(FM_Result_DONE, FM_Menu_dispatch(
        (struct FM_MenuRef){VALUE_ENABLED, FM_Menu_revision()}, applySelected, &called));
    EXPECT_EQ(FM_Result_REJECTED, nested_result);
    EXPECT_EQ(0, nested_calls);
    EXPECT_EQ(1, called);
    EXPECT_EQ(ACTION_ENABLED, actionProvider.last_apply_id);

    menuProvider.didRead = 0;
}

UTEST_MAIN();
