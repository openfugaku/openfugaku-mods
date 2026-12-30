#ifndef STOCK_ROW_FIXTURE_H
#define STOCK_ROW_FIXTURE_H

#include "fm_stock_action.h"

static inline enum FM_Result stock_preview(const struct x70_menu_row *row, uint32_t key)
{
    return FM_StockAction_change(row, FM_StockAction_setting(row), key, false) ?
        FM_Result_DONE : FM_Result_REJECTED;
}

static inline enum FM_Result stock_apply(const struct x70_menu_row *row, uint32_t key)
{
    return FM_StockAction_change(row, FM_StockAction_setting(row), key, true) ?
        FM_Result_DONE : FM_Result_REJECTED;
}

static inline bool stock_busy(const struct x70_menu_row *row)
{
    return FM_StockAction_busy(row, FM_StockAction_setting(row));
}

static inline uint32_t stock_current(const struct x70_menu_row *row)
{
    return FM_StockAction_current(row, FM_StockAction_setting(row));
}

static inline int stock_count(const struct x70_menu_row *row)
{
    return FM_StockAction_count(row, FM_StockAction_setting(row));
}

static inline bool stock_option(const struct x70_menu_row *row, int index, struct FM_ActionOption *out)
{
    return FM_StockAction_option(row, FM_StockAction_setting(row), index, out);
}

#endif
