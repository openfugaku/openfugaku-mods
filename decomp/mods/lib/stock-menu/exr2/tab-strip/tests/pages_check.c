/* Every page of stock's menu has a tab, also the pages mods add. */
#include <assert.h>
#include "../pages.h"

int main(void)
{
    int strip[5] = {0}, rows[5] = {0, 3, 0, 0, 0};
    unsigned int page;

    for (page = 0; page != 5; ++page) {
        assert(FM_StockTabStrip_firstRow(strip, 5, 1, (int)page) == (int)page);
        assert(FM_StockTabStrip_tab(1, 0, page) == page);
    }
    /* Page 6 of the shooting menu went to the first tab and highlighted none. */
    assert(FM_StockTabStrip_firstRow(strip, 5, 1, 5) == 4);
    assert(FM_StockTabStrip_firstRow(strip, 5, 1, 9) == 4);
    assert(FM_StockTabStrip_tab(1, 0, 5) == 4);
    assert(FM_StockTabStrip_tab(1, 1, 5) == 1);
    assert(FM_StockTabStrip_tab(0x37, 0, 3) == 2);
    assert(FM_StockTabStrip_tab(0x49, 0, 3) == 2);
    assert(FM_StockTabStrip_tab(0x20, 0, 7) == 7);
    /* A page starts at its first shown row; a hidden last tab is not one. */
    assert(FM_StockTabStrip_firstRow(rows, 5, 2, 1) == 3);
    strip[4] = 3;
    assert(FM_StockTabStrip_firstRow(strip, 5, 1, 5) == 3);
    assert(FM_StockTabStrip_firstRow(strip, 0, 1, 0) == -1);
    assert(FM_StockTabStrip_firstRow(strip, 5, 1, -1) == -1);
    /* LEFT on page 6 showed page 5. Only the last tab has later pages. */
    assert(FM_StockTabStrip_shownPage(1, 0, 4, 5) == 5);
    assert(FM_StockTabStrip_shownPage(1, 0, 4, 2) == 4);
    assert(FM_StockTabStrip_shownPage(1, 0, 3, 5) == 3);
    assert(FM_StockTabStrip_shownPage(1, 0, 3, 4) == 3);
    assert(FM_StockTabStrip_shownPage(1, 1, 1, 3) == 3);
    assert(FM_StockTabStrip_shownPage(0x49, 0, 2, 3) == 3);
    return 0;
}
