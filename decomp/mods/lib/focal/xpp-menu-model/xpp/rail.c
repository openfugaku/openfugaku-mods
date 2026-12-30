/* Stock XPP tabs mapped to Focal page divisions and the tab rail. */
#include "xpp_focal_menu.h"
#include "focal_menu_tabs.h"
#include "focal_components.h"

int Focalized_pageTabs(FM_MenuId id, struct Focalized_PageTabs *out)
{
    const int page = FM_XppMenu_pageIndex(id);
    if (page < 0 || !out) return 0;

    const unsigned int tab = (unsigned int)page;
    const int my = tab == fm_xpp_stock_menu.my_tab;
    const unsigned int rows = FM_XppMenu_rowCount(tab);
    const unsigned int raw_rows = my ? rows : FM_XppStock_tabRawCount(tab);
    const unsigned int size = FM_XppStock_tabPageSize(tab);
    const unsigned int pages = size ? (raw_rows + size - 1) / size : 0;
    if (!pages || pages > FOCALIZED_PAGE_TABS) return 0;

    out->count = (unsigned char)pages;
    out->rows = (unsigned char)size;
    unsigned int row = 0;
    for (unsigned int i = 0; i < pages; ++i) {
        out->artwork[i] = fm_xpp_stock_menu.tabs[tab].page_artwork;
        out->first_row[i] = (unsigned short)row;
        const unsigned int end = (i + 1) * size;
        while (row < rows && (my ? row : FM_XppStock_tabRawIndex(tab, row)) < end) ++row;
        out->row_count[i] = (unsigned short)(row - out->first_row[i]);
    }
    return 1;
}

int Focalized_pageRail(FM_MenuId id, struct Focalized_RailEntry *out)
{
    if (FM_XppMenu_pageIndex(id) < 0 || !out) return 0;
    const unsigned int count = FM_XppMenu_tabCount();
    const unsigned int *icons = Focalized_railIcons();
    unsigned int tab = 0;
    for (; tab < count && tab < FOCALIZED_RAIL_ENTRIES; ++tab) {
        const struct FM_XppStockTab *entry = &fm_xpp_stock_menu.tabs[tab];
        char title[FOCAL_TEXT_BYTES];
        out[tab] = (struct Focalized_RailEntry){
            .glyph = FM_XppMenu_tabTitle(tab, title, sizeof title) ?
                FM_XppStock_captionGlyph(title) : 0,
            .tab = (unsigned char)tab,
            .page = (unsigned char)tab,
            .accent = entry->accent,
            .divider = entry->divider,
            .dimmed = FM_XppMenu_myEmpty(tab),
            .icon = icons ? icons[tab] : 0,
        };
    }
    return (int)tab;
}

unsigned short Focalized_pageRailWidth(void)
{
    return Focal_theme()->list_left;
}

int Focalized_pageAccent(FM_MenuId id)
{
    const int page = FM_XppMenu_pageIndex(id);
    return page < 0 ? -1 : fm_xpp_stock_menu.tabs[page].accent;
}
