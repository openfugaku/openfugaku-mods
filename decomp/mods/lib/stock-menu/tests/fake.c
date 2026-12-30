#include "fm_stock_menu.h"

/* An ordered stock catalog with a hidden row and a shared setting
 * occurrence. The fake defines the interface directly: a body's provider is
 * the only implementation, and there is no fallback. */
static const struct FM_StockMenuItem rows[] = {
    {11, FM_STOCK_MENU_SETTING, 101, 201, 0, 1, 1, 0x21, 0},
    {12, FM_STOCK_MENU_PAGE, 102, 202, 2, 0, 1, 0x22, 2},
    {13, FM_STOCK_MENU_SETTING, 103, 203, 0, 1, 0, 0x23, 3}
};
int FM_StockMenu_capabilities(struct FM_StockMenuCapabilities *out)
{ if (!out) return -1; *out = (struct FM_StockMenuCapabilities){1, 0}; return 1; }
int FM_StockMenu_root(enum FM_StockMenuRoot root, FM_StockMenuPage *page)
{ if (!page) return -1; if (root != FM_STOCK_MENU_SHOOTING) return 0; *page = 1; return 1; }
int FM_StockMenu_place(FM_StockMenuPlace place, FM_StockMenuRow *row)
{ if (!row) return -1; if (place != 1) return 0; *row = 12; return 1; }
int FM_StockMenu_rowCount(FM_StockMenuPage page, unsigned int *count)
{ if (!count) return -1; if (page != 1) return 0; *count = 3; return 1; }
int FM_StockMenu_row(FM_StockMenuPage page, unsigned int index, struct FM_StockMenuItem *item)
{ if (!item) return -1; if (page != 1 || index >= 3) return 0; *item = rows[index]; return 1; }
int FM_StockMenu_find(FM_StockMenuRow row, struct FM_StockMenuItem *item)
{
    unsigned int i;
    if (!item) return -1;
    for (i = 0; i < 3; ++i) if (rows[i].id == row) { *item = rows[i]; return 1; }
    return 0;
}
int FM_StockMenu_rowPage(FM_StockMenuRow row, FM_StockMenuPage *page, unsigned int *index)
{
    if (!page || !index) return -1;
    if (row < 11 || row > 13) return 0;
    *page = 1;
    *index = row - 11;
    return 1;
}
int FM_StockMenu_parent(FM_StockMenuPage page, FM_StockMenuPage *parent, unsigned int *index)
{
    if (!parent || !index) return -1;
    if (page != 2) return 0;
    *parent = 1;
    *index = 1;
    return 1;
}
int FM_StockMenu_rowByKey(FM_StockMenuPage page, unsigned int key, FM_StockMenuRow *row)
{
    unsigned int i;
    if (!row) return -1;
    if (page != 1) return 0;
    for (i = 0; i < 3; ++i) if (rows[i].key == key) { *row = rows[i].id; return 1; }
    return 0;
}
int FM_StockMenu_pageSetting(FM_StockMenuPage page, FM_StockSetting *setting)
{
    if (!setting) return -1;
    if (page == 1) { *setting = 100; return 1; }
    if (page == 2) { *setting = 200; return 1; }
    return 0;
}
unsigned int FM_StockMenu_qCount(void) { return 1; }
int FM_StockMenu_qSetting(unsigned int slot, FM_StockSetting *setting)
{ if (!setting) return -1; if (slot) return 0; *setting = 1; return 1; }
int FM_StockMenu_qKey(unsigned int slot, unsigned int *key)
{ if (!key) return -1; if (slot) return 0; *key = 0x21; return 1; }
int FM_StockMenu_qVisitChoices(unsigned int slot, FM_StockMenuQVisitor visit, void *context)
{
    if (!visit) return -1;
    if (slot) return 0;
    if (visit(context, 0x21, 1)) visit(context, 0x22, 1);
    return 1;
}
int FM_StockMenu_qChoiceCount(unsigned int slot, unsigned int *count)
{ if (!count) return -1; if (slot) return 0; *count = 2; return 1; }
int FM_StockMenu_qChoiceKey(unsigned int slot, unsigned int index, unsigned int *key)
{
    if (!key) return -1;
    if (slot || index > 1) return 0;
    *key = index ? 0x22 : 0x21;
    return 1;
}
int FM_StockMenu_qChoiceAllowed(unsigned int slot, unsigned int key, unsigned int *allowed)
{
    if (!allowed) return -1;
    if (slot || (key != 0x21 && key != 0x22)) return 0;
    *allowed = 1;
    return 1;
}
int FM_StockMenu_qRecord(FM_StockSetting setting, unsigned int key, unsigned int word,
                         FM_StockResource *resource)
{
    if (!resource) return -1;
    if (setting != 1 || (key != 0x21 && key != 0x22) || word > 1) return 0;
    *resource = 100u + (key == 0x22 ? 10u : 0u) + word;
    return 1;
}
int FM_StockMenu_qTileRecord(unsigned int slot, unsigned int word, FM_StockResource *resource)
{
    if (!resource) return -1;
    if (slot || word > 1) return 0;
    *resource = 200u + word;
    return 1;
}
unsigned int FM_StockMenu_fnCount(void) { return 0; }
int FM_StockMenu_fnSetting(unsigned int button, FM_StockSetting *setting)
{ (void)button; (void)setting; return 0; }
