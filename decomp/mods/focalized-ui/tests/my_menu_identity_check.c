#include <assert.h>

#include "../../lib/menu-provider-stock/xpp/identity.c"

static FM_MenuId root = FM_MENU_NONE;
FM_MenuId FM_Menu_getRootId(void) { return root; }

#define OCCURRENCE_COUNT (sizeof occurrences / sizeof occurrences[0])
static struct menu_table sections[OCCURRENCE_COUNT];
static struct menu_row leaves[OCCURRENCE_COUNT][OCCURRENCE_COUNT];
/* One mod row in tab 0, after the stock rows: it has no catalog name. */
#define MOD_KEY 0xfff0u
#define MOD_VISIBLE OCCURRENCE_COUNT
#define MOD_ID FM_Id_make(FM_XPP_STOCK_ROW_FIRST, MOD_KEY)

const char *xpp_menu_row_identity(unsigned int key)
{
    return key == MOD_KEY ? "fixture_mod" : NULL;
}

static unsigned int section_slot(FM_MenuId opener)
{
    for (unsigned int i = 0; i < OCCURRENCE_COUNT; ++i)
        if (occurrences[i].tab + FM_XPP_STOCK_ROW_FIRST == FM_Id_number(opener) &&
            occurrences[i].opener == FM_Id_item(opener)) return i;
    return OCCURRENCE_COUNT;
}

int FM_XppMenu_rowOf(FM_MenuId id, unsigned int *tab, unsigned int *visible)
{
    if (id == MOD_ID) {
        *tab = 0;
        *visible = MOD_VISIBLE;
        return 1;
    }
    unsigned int slot = section_slot(id);
    if (slot == OCCURRENCE_COUNT) return 0;
    *tab = occurrences[slot].tab;
    *visible = slot;
    return 1;
}

unsigned int FM_XppMenu_rowKey(unsigned int tab, unsigned int visible)
{
    if (visible == MOD_VISIBLE) return MOD_KEY;
    /* The mod scan walks every row of tab 0 by stock index. */
    if (tab != occurrences[visible].tab) return 0xffffu;
    return occurrences[visible].opener;
}

unsigned int FM_XppMenu_tabCount(void) { return 1; }
unsigned int FM_XppMenu_rowCount(unsigned int tab) { return tab ? 0 : OCCURRENCE_COUNT + 1; }
FM_MenuId FM_XppMenu_rowId(unsigned int tab, unsigned int row)
{
    (void)tab;
    if (row == MOD_VISIBLE) return MOD_ID;
    return FM_Id_make(FM_XPP_STOCK_ROW_FIRST + occurrences[row].tab, occurrences[row].opener);
}

int FM_XppMenu_sectionLocation(FM_MenuId id, const struct menu_table **table, unsigned int *raw)
{
    unsigned int slot = section_slot(id);
    if (slot == OCCURRENCE_COUNT) return 0;
    *table = &sections[slot];
    *raw = 0;
    return 1;
}

const struct menu_table *FM_XppMenu_rowSection(const struct menu_table *table, unsigned int raw)
{
    assert(raw == 0);
    return table;
}

FM_MenuId FM_XppMenu_sectionRow(FM_MenuId parent, unsigned int raw)
{
    return FM_Id_make(FM_XPP_SECTION_ROW_FIRST + section_slot(parent), raw);
}

int FM_XppMenu_sectionRowOf(FM_MenuId id, FM_MenuId *page,
                            const struct menu_table **table, unsigned int *raw)
{
    unsigned int number = FM_Id_number(id);
    if (number < FM_XPP_SECTION_ROW_FIRST) return 0;
    unsigned int slot = number - FM_XPP_SECTION_ROW_FIRST;
    if (slot >= OCCURRENCE_COUNT || FM_Id_item(id) >= sections[slot].count) return 0;
    *page = FM_Id_make(FM_XPP_STOCK_ROW_FIRST + occurrences[slot].tab, occurrences[slot].opener);
    *table = &sections[slot];
    *raw = FM_Id_item(id);
    return 1;
}

unsigned int FM_XppStock_tableRows(const struct menu_table *table)
{
    return table->count;
}

int main(void)
{
    FM_MenuId ids[OCCURRENCE_COUNT];
    /* The fixture deliberately assigns raw indexes in a different order
     * from the generated names. Several pages share some child keys. */
    for (unsigned int i = OCCURRENCE_COUNT; i-- > 0;) {
        if (occurrences[i].child < 0) continue;
        FM_MenuId opener = FM_Id_make(FM_XPP_STOCK_ROW_FIRST + occurrences[i].tab,
                                     occurrences[i].opener);
        const unsigned int slot = section_slot(opener);
        sections[slot].rows = leaves[slot];
        leaves[slot][sections[slot].count++].key = (unsigned int)occurrences[i].child;
    }
    assert(FM_MenuBody_stockNamed(occurrences[0].name) == FM_MENU_NONE);
    assert(FM_MenuBody_stockNamed("mod:fixture_mod") == FM_MENU_NONE);
    assert(!FM_MenuBody_stockReference(MOD_ID));
    assert(!FM_MenuBody_stockPinnable(MOD_ID));
    root = FM_Id_make(FM_ID_STOCK_MENU_FIRST, 0xffffu);
    for (unsigned int i = 0; i < OCCURRENCE_COUNT; ++i) {
        const char *reference = occurrences[i].name;
        ids[i] = FM_MenuBody_stockNamed(reference);
        assert(ids[i] != FM_MENU_NONE);
        assert(!strcmp(reference, FM_MenuBody_stockReference(ids[i])));
        assert(FM_MenuBody_stockPinnable(ids[i]) == (strcmp(reference, "stock:setup.my_menu_setting") != 0));
        assert(FM_XppMenu_legacyMyMenuSetting(ids[i]) == !FM_MenuBody_stockPinnable(ids[i]));
        for (unsigned int j = 0; j < i; ++j) assert(ids[i] != ids[j]);
    }
    assert(FM_MenuBody_stockNamed("stock:unknown") == FM_MENU_NONE);
    assert(!strcmp(FM_MenuBody_stockReference(MOD_ID), "mod:fixture_mod"));
    assert(FM_MenuBody_stockNamed("mod:fixture_mod") == MOD_ID);
    assert(FM_MenuBody_stockPinnable(MOD_ID));
    assert(!FM_XppMenu_legacyMyMenuSetting(MOD_ID));
    assert(FM_MenuBody_stockNamed("mod:unknown") == FM_MENU_NONE);
}
