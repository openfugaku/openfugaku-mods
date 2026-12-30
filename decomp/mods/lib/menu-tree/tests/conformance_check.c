/* The provider conformance walk: a good tree passes, and each structural
 * violation is reported as the first failure. */
#include "conformance.h"
#include "fake_providers.h"
#include "utest.h"

static struct FM_FakeNode *node(struct FM_FakeMenuProvider *fake, FM_MenuId id,
                                FM_MenuId parent, enum FM_MenuKind kind)
{
    struct FM_FakeNode *result = FM_FakeMenuProvider_add(fake, id, parent);

    if (result) result->node.kind = kind;
    return result;
}

UTEST(conformance, good_tree_with_a_link)
{
    struct FM_FakeMenuProvider fake;
    struct FM_FakeNode *root;
    struct FM_FakeNode *group;
    struct FM_FakeNode *link;
    FM_MenuId rootChildren[] = {2, 3, 4, 5};
    FM_MenuId groupChildren[] = {6, 7};

    FM_FakeMenuProvider_init(&fake);
    root = node(&fake, 1, FM_MENU_NONE, FM_MenuKind_PAGE);
    group = node(&fake, 2, 1, FM_MenuKind_GROUP);
    node(&fake, 3, 1, FM_MenuKind_VALUE);
    node(&fake, 4, 1, FM_MenuKind_INFO);
    link = node(&fake, 5, 1, FM_MenuKind_LINK);
    link->node.target = 3;
    node(&fake, 6, 2, FM_MenuKind_VALUE);
    node(&fake, 7, 2, FM_MenuKind_COMMAND);
    FM_FakeMenuProvider_setChildren(&fake, root, rootChildren, 4);
    FM_FakeMenuProvider_setChildren(&fake, group, groupChildren, 2);
    FM_MenuBody_publish();
    EXPECT_EQ(FM_MenuConformance_OK, FM_Menu_checkRegistered());
}

UTEST(conformance, reports_an_id_seen_twice)
{
    struct FM_FakeMenuProvider fake;
    struct FM_FakeNode *root;
    FM_MenuId children[] = {2, 2};

    FM_FakeMenuProvider_init(&fake);
    root = node(&fake, 1, FM_MENU_NONE, FM_MenuKind_PAGE);
    node(&fake, 2, 1, FM_MenuKind_INFO);
    FM_FakeMenuProvider_setChildren(&fake, root, children, 2);
    FM_MenuBody_publish();
    EXPECT_EQ(FM_MenuConformance_ID_SEEN_TWICE, FM_Menu_checkRegistered());
}

UTEST(conformance, reports_a_child_under_the_wrong_parent)
{
    struct FM_FakeMenuProvider fake;
    struct FM_FakeNode *root;
    FM_MenuId children[] = {2};

    FM_FakeMenuProvider_init(&fake);
    root = node(&fake, 1, FM_MENU_NONE, FM_MenuKind_PAGE);
    node(&fake, 2, 99, FM_MenuKind_INFO);
    FM_FakeMenuProvider_setChildren(&fake, root, children, 1);
    FM_MenuBody_publish();
    EXPECT_EQ(FM_MenuConformance_PARENT_MISMATCH, FM_Menu_checkRegistered());
}

UTEST(conformance, reports_a_child_count_larger_than_the_list)
{
    struct FM_FakeMenuProvider fake;
    struct FM_FakeNode *root;
    FM_MenuId children[] = {2, 3};

    FM_FakeMenuProvider_init(&fake);
    root = node(&fake, 1, FM_MENU_NONE, FM_MenuKind_PAGE);
    node(&fake, 2, 1, FM_MenuKind_INFO);
    node(&fake, 3, 1, FM_MenuKind_INFO);
    FM_FakeMenuProvider_setChildren(&fake, root, children, 2);
    root->node.child_count = 3;
    FM_MenuBody_publish();
    EXPECT_EQ(FM_MenuConformance_CHILD_COUNT, FM_Menu_checkRegistered());
}

UTEST(conformance, reports_a_child_count_smaller_than_the_list)
{
    struct FM_FakeMenuProvider fake;
    struct FM_FakeNode *root;
    FM_MenuId children[] = {2, 3};

    FM_FakeMenuProvider_init(&fake);
    root = node(&fake, 1, FM_MENU_NONE, FM_MenuKind_PAGE);
    node(&fake, 2, 1, FM_MenuKind_INFO);
    node(&fake, 3, 1, FM_MenuKind_INFO);
    FM_FakeMenuProvider_setChildren(&fake, root, children, 2);
    root->node.child_count = 1;
    FM_MenuBody_publish();
    EXPECT_EQ(FM_MenuConformance_CHILD_COUNT, FM_Menu_checkRegistered());
}

UTEST_MAIN();
