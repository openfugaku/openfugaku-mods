#include "fm_menu_body.h"
#include "fm_xpp_menu_rows.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_lists.h"
#include <string.h>

/* X-T20 mod rows that the entry list places in stock tabs (an XPP_MENU_ENTRY
 * or an X70_MENU_ITEM row, or a row of a section such a row opens) have no
 * declared menu-tree node. Their reference is "mod:" and the declaration's
 * stable identity, the name their row ids are derived from. */
#if defined(FM_XT20_STOCK_MENU) && defined(FM_XPP_NATIVE_FOCAL_MENU) && defined(XPP_MENU_LAYOUT)
#include "xpp_menu_entries.h"
#define ENTRY_ROW_NAMES 1
#define MOD_PREFIX "mod:"
#endif

static const struct {
    unsigned short tab, opener;
    short child;
    unsigned short pinnable;
    const char *name;
} occurrences[] = {
#include "my_menu_stock.generated.h"
};

static FM_MenuId occurrence_node(unsigned int index)
{
    const unsigned int tab = occurrences[index].tab;
    FM_MenuId opener = FM_Id_make(FM_XPP_STOCK_ROW_FIRST + tab, occurrences[index].opener);
    unsigned int actual_tab, visible;
    if (!FM_XppMenu_rowOf(opener, &actual_tab, &visible)) return FM_MENU_NONE;
    if (occurrences[index].child < 0) return opener;
    const struct menu_table *table;
    unsigned int raw;
    if (!FM_XppMenu_sectionLocation(opener, &table, &raw)) return FM_MENU_NONE;
    const struct menu_table *section = FM_XppMenu_rowSection(table, raw);
    for (unsigned int i = 0, count = FM_XppStock_tableRows(section); i < count; ++i)
        if (section->rows[i].key == (unsigned int)occurrences[index].child)
            return FM_XppMenu_sectionRow(opener, i);
    return FM_MENU_NONE;
}

static int lookup(const char *name)
{
    unsigned int first = 0, end = sizeof occurrences / sizeof occurrences[0];
    while (first < end) {
        const unsigned int middle = first + (end - first) / 2;
        const int cmp = strcmp(name, occurrences[middle].name);
        if (!cmp) return (int)middle;
        if (cmp < 0) end = middle;
        else first = middle + 1;
    }
    return -1;
}

#ifdef ENTRY_ROW_NAMES
static const char *row_identity(FM_MenuId id)
{
    const struct menu_table *section;
    FM_MenuId opener = id;
    unsigned int raw, tab, visible;
    if (FM_XppMenu_sectionRowOf(id, &opener, &section, &raw))
        return xpp_menu_row_identity(section->rows[raw].key);
    if (!FM_XppMenu_rowOf(id, &tab, &visible)) return NULL;
    return xpp_menu_row_identity(FM_XppMenu_rowKey(tab, visible));
}

static FM_MenuId entry_row_named(const char *identity)
{
    for (unsigned int tab = 0, tabs = FM_XppMenu_tabCount(); tab < tabs; ++tab) {
        for (unsigned int row = 0, rows = FM_XppMenu_rowCount(tab); row < rows; ++row) {
            const FM_MenuId opener = FM_XppMenu_rowId(tab, row);
            const char *own = xpp_menu_row_identity(FM_XppMenu_rowKey(tab, row));
            if (own && !strcmp(own, identity)) return opener;
            const struct menu_table *table;
            unsigned int raw;
            if (!FM_XppMenu_sectionLocation(opener, &table, &raw)) continue;
            const struct menu_table *section = FM_XppMenu_rowSection(table, raw);
            for (unsigned int i = 0, count = FM_XppStock_tableRows(section); i < count; ++i) {
                const char *child = xpp_menu_row_identity(section->rows[i].key);
                if (child && !strcmp(child, identity)) return FM_XppMenu_sectionRow(opener, i);
            }
        }
    }
    return FM_MENU_NONE;
}

static const char *entry_row_reference(FM_MenuId id)
{
    /* The returned name is copied or compared before the next call. */
    static char name[64];
    const char *identity = row_identity(id);
    if (!identity || strlen(identity) + sizeof MOD_PREFIX > sizeof name) return NULL;
    strcpy(name, MOD_PREFIX);
    strcat(name, identity);
    return name;
}
#endif

FM_MenuId FM_MenuBody_stockNamed(const char *name)
{
    if (!name || FM_Menu_getRootId() == FM_MENU_NONE) return FM_MENU_NONE;
#ifdef ENTRY_ROW_NAMES
    if (!strncmp(name, MOD_PREFIX, sizeof MOD_PREFIX - 1))
        return entry_row_named(name + sizeof MOD_PREFIX - 1);
#endif
    const int index = lookup(name);
    return index < 0 ? FM_MENU_NONE : occurrence_node((unsigned int)index);
}

const char *FM_MenuBody_stockReference(FM_MenuId id)
{
    const struct menu_table *section;
    FM_MenuId opener = id;
    unsigned int raw, tab, visible;
    int child = -1;
    if (FM_Menu_getRootId() == FM_MENU_NONE) return NULL;
    if (FM_XppMenu_sectionRowOf(id, &opener, &section, &raw))
        child = (int)section->rows[raw].key;
    if (!FM_XppMenu_rowOf(opener, &tab, &visible)) return NULL;
    const unsigned int key = FM_XppMenu_rowKey(tab, visible);
    for (unsigned int i = 0; i < sizeof occurrences / sizeof occurrences[0]; ++i)
        if (occurrences[i].tab == tab && occurrences[i].opener == key &&
            occurrences[i].child == child && occurrence_node(i) == id)
            return occurrences[i].name;
#ifdef ENTRY_ROW_NAMES
    return entry_row_reference(id);
#else
    return NULL;
#endif
}

bool FM_MenuBody_stockPinnable(FM_MenuId id)
{
    const char *key = FM_MenuBody_stockReference(id);
    if (!key) return false;
#ifdef ENTRY_ROW_NAMES
    if (!strncmp(key, MOD_PREFIX, sizeof MOD_PREFIX - 1)) return true;
#endif
    return occurrences[lookup(key)].pinnable != 0;
}

int FM_XppMenu_legacyMyMenuSetting(FM_MenuId id)
{
    const struct menu_table *table;
    FM_MenuId opener;
    unsigned int raw, tab, visible;
    if (!FM_XppMenu_sectionRowOf(id, &opener, &table, &raw) ||
        !FM_XppMenu_rowOf(opener, &tab, &visible)) return 0;
    for (unsigned int i = 0; i < sizeof occurrences / sizeof occurrences[0]; ++i)
        if (!occurrences[i].pinnable && occurrences[i].tab == tab &&
            occurrences[i].opener == FM_XppMenu_rowKey(tab, visible) &&
            (unsigned int)occurrences[i].child == table->rows[raw].key) return 1;
    return 0;
}
