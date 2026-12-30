#include <assert.h>
#include "fm_stock_menu.h"

static int checkChoice(void *context, unsigned int key, unsigned int allowed)
{
    unsigned int *seen = context;
    assert(!*seen && key == 0x21 && allowed);
    ++*seen;
    return 0;
}

int main(void)
{
    struct FM_StockMenuCapabilities caps;
    struct FM_StockMenuItem first, hidden, by_id;
    FM_StockMenuPage root;
    FM_StockMenuRow place;
    FM_StockMenuPage page;
    FM_StockSetting setting;
    FM_StockResource resource;
    unsigned int count, index, key, allowed;
    assert(FM_StockMenu_capabilities(&caps) == 1 && caps.q_layout && !caps.fn_layout);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &root) == 1 && root == 1);
    assert(FM_StockMenu_root(FM_STOCK_MENU_PLAYBACK, &root) == 0);
    assert(FM_StockMenu_place(1, &place) == 1 && place == 12);
    assert(FM_StockMenu_rowCount(1, &count) == 1 && count == 3);
    assert(FM_StockMenu_row(1, 0, &first) == 1 && first.listed && first.status == 0);
    assert(FM_StockMenu_row(1, 1, &by_id) == 1 && by_id.status == 2);
    assert(FM_StockMenu_row(1, 2, &hidden) == 1 && !hidden.listed && hidden.status == 3);
    assert(first.id != hidden.id && first.setting == hidden.setting);
    assert(FM_StockMenu_find(hidden.id, &by_id) == 1 && by_id.id == hidden.id);
    assert(first.key == 0x21 && hidden.key == 0x23);
    assert(FM_StockMenu_rowPage(12, &page, &index) == 1 && page == 1 && index == 1);
    assert(FM_StockMenu_rowPage(99, &page, &index) == 0);
    assert(FM_StockMenu_rowPage(12, 0, &index) == -1);
    assert(FM_StockMenu_parent(2, &page, &index) == 1 && page == 1 && index == 1);
    assert(FM_StockMenu_parent(1, &page, &index) == 0 && FM_StockMenu_parent(9, &page, &index) == 0);
    assert(FM_StockMenu_rowByKey(1, 0x22, &place) == 1 && place == 12);
    assert(FM_StockMenu_rowByKey(1, 0x30, &place) == 0 && FM_StockMenu_rowByKey(2, 0x21, &place) == 0);
    assert(FM_StockMenu_pageSetting(1, &setting) == 1 && setting == 100);
    assert(FM_StockMenu_pageSetting(2, &setting) == 1 && setting == 200);
    assert(FM_StockMenu_pageSetting(9, &setting) == 0 && FM_StockMenu_pageSetting(1, 0) == -1);
    assert(FM_StockMenu_row(1, 3, &by_id) == 0 && FM_StockMenu_find(99, &by_id) == 0);
    assert(FM_StockMenu_qCount() == 1 && FM_StockMenu_qSetting(0, &setting) == 1 && setting == 1);
    assert(FM_StockMenu_qKey(0, &key) == 1 && key == 0x21 && FM_StockMenu_qKey(1, &key) == 0);
    assert(FM_StockMenu_qKey(0, 0) == -1);
    assert(FM_StockMenu_qChoiceCount(0, &count) == 1 && count == 2);
    assert(FM_StockMenu_qChoiceKey(0, 0, &key) == 1 && key == 0x21);
    assert(FM_StockMenu_qChoiceKey(0, 1, &key) == 1 && key == 0x22);
    assert(FM_StockMenu_qChoiceKey(0, 2, &key) == 0);
    assert(FM_StockMenu_qChoiceAllowed(0, 0x21, &allowed) == 1 && allowed == 1);
    assert(FM_StockMenu_qChoiceAllowed(0, 0x23, &allowed) == 0);
    unsigned int seen = 0;
    assert(FM_StockMenu_qVisitChoices(0, checkChoice, &seen) == 1 && seen == 1);
    assert(FM_StockMenu_qVisitChoices(2, checkChoice, &seen) == 0);
    assert(FM_StockMenu_qVisitChoices(0, 0, &seen) == -1);
    assert(FM_StockMenu_qRecord(1, 0x22, 1, &resource) == 1 && resource == 111);
    assert(FM_StockMenu_qRecord(9, 0x21, 0, &resource) == 0);
    assert(FM_StockMenu_qTileRecord(0, 1, &resource) == 1 && resource == 201);
    assert(FM_StockMenu_qTileRecord(1, 0, &resource) == 0);
    assert(FM_StockMenu_fnCount() == 0 && FM_StockMenu_fnSetting(0, &setting) == 0);
    assert(FM_StockMenu_row(1, 0, 0) == -1 && FM_StockMenu_capabilities(0) == -1);
    return 0;
}
