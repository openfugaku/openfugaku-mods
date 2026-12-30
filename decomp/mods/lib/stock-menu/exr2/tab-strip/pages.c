#include "pages.h"

enum { ROOT_SHOOTING = 1, ROOT_PLAYBACK = 0x37, ROOT_SETUP = 0x49 };
enum { ROW_HIDDEN = 3 };

int FM_StockTabStrip_firstRow(const int *states, unsigned int rows, int per_page, int page)
{
    unsigned int row, shown = 0, first = 0;
    int found = -1;

    if (page < 0 || per_page <= 0) return -1;
    for (row = 0; row < rows; ++row) {
        if (states[row] == ROW_HIDDEN || shown++ != first) continue;
        found = (int)row;
        if (!page--) break;
        first += (unsigned int)per_page;
    }
    return found;
}

unsigned int FM_StockTabStrip_tab(unsigned int root, int short_menu, unsigned int page)
{
    unsigned int last;
    switch (root) {
    case ROOT_SHOOTING: last = short_menu ? 1u : 4u; break;
    case ROOT_PLAYBACK: case ROOT_SETUP: last = 2u; break;
    default: return page;
    }
    return page < last ? page : last;
}

unsigned int FM_StockTabStrip_shownPage(unsigned int root, int short_menu, unsigned int page, unsigned int left)
{
    return left > page && FM_StockTabStrip_tab(root, short_menu, left) == page ? left : page;
}
