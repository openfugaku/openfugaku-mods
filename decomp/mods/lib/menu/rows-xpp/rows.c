#include "fm_xpp_menu_rows.h"
#include "xpp_menu_entries.h"
#include "xpp_menu_lists.h"

extern unsigned int menucom_request(unsigned int property, unsigned int value);

unsigned int FM_XppMenu_visibleRows(const struct menu_table *table, unsigned int count,
                                  unsigned int empty_key, unsigned char *states,
                                  unsigned short *visible_rows)
{
    unsigned int visible = 0;
    for (unsigned int raw = 0; raw < count; ++raw) {
        const unsigned int key = table->rows[raw].key;
        const unsigned int state = key == empty_key ? FM_XppMenu_HIDDEN :
            menucom_request(table->property, key) & 0xffu;
        states[raw] = (unsigned char)state;
        if (state != FM_XppMenu_HIDDEN) visible_rows[visible++] = (unsigned short)raw;
    }
    return visible;
}

static uint32_t identity(const char *name)
{
    uint32_t hash = 2166136261u;
    while (*name) hash = (hash ^ (unsigned char)*name++) * 16777619u;
    return hash;
}

FM_MenuId FM_XppMenu_rowId(unsigned int tab, unsigned int row)
{
    const unsigned int key = FM_XppMenu_rowKey(tab, row);
    const char *name = xpp_menu_row_identity(key);
    if (!name)
        return FM_Id_make(FM_XPP_STOCK_ROW_FIRST + tab, key);
    /* The native injected key depends on registration order. Use declaration
     * data and keep distinct appearances of the same item in separate tabs. */
    const uint32_t hash = identity(name);
    return FM_Id_make(FM_XPP_MOD_ROW_FIRST + (tab << 8) + ((hash >> 16) & 0xff), hash);
}

int FM_XppMenu_rowOf(FM_MenuId id, unsigned int *tab, unsigned int *row)
{
    const unsigned int number = FM_Id_number(id);
    if (number < FM_XPP_STOCK_ROW_FIRST || number >= FM_XPP_MOD_ROW_FIRST + (8 << 8))
        return 0;
    const unsigned int index = number < FM_XPP_MOD_ROW_FIRST ?
        number - FM_XPP_STOCK_ROW_FIRST : (number - FM_XPP_MOD_ROW_FIRST) >> 8;
    if (index >= FM_XppMenu_tabCount()) return 0;
    for (unsigned int i = 0, count = FM_XppMenu_rowCount(index); i < count; ++i) {
        if (number < FM_XPP_MOD_ROW_FIRST) {
            if (FM_XppMenu_rowKey(index, i) != FM_Id_item(id)) continue;
        } else if (FM_XppMenu_rowId(index, i) != id) {
            continue;
        }
        *tab = index;
        *row = i;
        return 1;
    }
    return 0;
}
