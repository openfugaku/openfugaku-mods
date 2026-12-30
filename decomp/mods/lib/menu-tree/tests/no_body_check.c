/* Link the real readers and projection helpers without a menu body. */
#include "fm_mod_menu.h"
#include "fm_stock_names.h"
#include "utest.h"

const struct FM_ModMenuNode FM_modMenuNodes[] = {
    {.kind = FM_MenuKind_LINK, .ref = FM_ID_MOD_FIRST + 1},
    {.kind = FM_MenuKind_INFO, .label = "VERSION"},
};
const uint16_t FM_modMenuNodeCount = 2;
const struct FM_ModMenuAttachment FM_modMenuAttachments[] = {{0}};
const uint16_t FM_modMenuAttachmentCount = 0;
const struct FM_ModMenuText FM_modMenuTexts[] = {{0}};
const uint16_t FM_modMenuTextCount = 0;
const struct FM_ModMenuRows FM_modMenuRows[] = {{0}};
const uint16_t FM_modMenuRowsCount = 0;
const struct FM_ModMenuHooks FM_modMenuHooks[] = {{0}};
const uint16_t FM_modMenuHookCount = 0;
const struct FM_ModMenuViews FM_modMenuViews[] = {{0}};
const uint16_t FM_modMenuViewsCount = 0;
FM_MenuViewFunction *const *const FM_menuViews[] = {0};
const uint16_t FM_menuViewCount = 0;

UTEST(no_menu_body, declarations_remain_available_to_projection)
{
    struct FM_MenuNode out;
    const FM_MenuId link = FM_Id_make(FM_ID_MOD_FIRST, 0);
    const FM_MenuId target = FM_Id_make(FM_ID_MOD_FIRST + 1, 0);

    EXPECT_EQ(link, FM_ModMenu_linkTo(link, target));
    ASSERT_EQ(FM_Result_DONE, FM_ModMenu_ownNode(link, &out));
    EXPECT_EQ(target, out.target);
    ASSERT_EQ(FM_Result_DONE, FM_ModMenu_ownNode(target, &out));
    EXPECT_STREQ("VERSION", out.label.utf8);
}

UTEST(no_menu_body, readers_stay_unavailable)
{
    struct FM_MenuNode out;
    struct FM_MenuRow row;
    const FM_MenuId id = FM_Id_make(FM_ID_MOD_FIRST, 0);
    const FM_MenuRevision before = FM_Menu_revision();

    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getRootId());
    EXPECT_EQ(FM_Result_REJECTED, FM_Menu_getNode(id, &out));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getParentId(id));
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_getChildId(id, -1));
    EXPECT_EQ(-1, FM_Menu_getRows(id, &row, 1));
    FM_Menu_enter(id);
    EXPECT_TRUE(FM_Menu_presenting());
    FM_Menu_leave(id);
    EXPECT_FALSE(FM_Menu_presenting());
    EXPECT_EQ(before, FM_Menu_revision());
}

UTEST(no_menu_body, stock_names_are_unavailable)
{
    const FM_MenuId row = FM_Id_make(FM_ID_STOCK_MENU_FIRST, 1);
    EXPECT_EQ(FM_MENU_NONE, FM_Menu_stockNamed("stock:shooting.film_simulation"));
    EXPECT_FALSE(FM_Menu_stockReference(row));
    EXPECT_FALSE(FM_Menu_stockPinnable(row));
}

UTEST_MAIN();
