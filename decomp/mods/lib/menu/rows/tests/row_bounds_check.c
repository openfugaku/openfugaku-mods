#include "x70_menu.h"
#include "x70_menu_rows.h"
#include "utest.h"

extern unsigned int menu_test_settings_generation, menu_test_presentation_generation;

UTEST(row_bounds, topology_changes_refresh_bounds)
{
    struct x70_menu_record records[3] = {0};
    struct x70_menu_child children[] = {{1, 0}, {2, 0}, {X70_MENU_CHILD_END_KEY, 0}};
    struct x70_menu_node page = {.children_18 = children, .records_1c = records};
    EXPECT_EQ(2u, x70_menu_node_raw_count(&page));
    EXPECT_EQ(2u, x70_menu_node_raw_count(&page));
    children[1].key = X70_MENU_CHILD_END_KEY;
    ++menu_test_presentation_generation;
    EXPECT_EQ(1u, x70_menu_node_raw_count(&page));
    children[1].key = 2;
    ++menu_test_settings_generation;
    EXPECT_EQ(2u, x70_menu_node_raw_count(&page));
    struct x70_menu_child empty[] = {{X70_MENU_CHILD_END_KEY, 0}};
    page.children_18 = empty;
    EXPECT_EQ(0u, x70_menu_node_raw_count(&page));
    page.children_18 = (void *)1;
    EXPECT_EQ(0u, x70_menu_node_raw_count(&page));
    EXPECT_EQ(0u, x70_menu_node_raw_count(0));
}

UTEST_MAIN();
