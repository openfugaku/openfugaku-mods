#ifndef FM_ACTIONS_STOCK_H
#define FM_ACTIONS_STOCK_H

#include "fm_actions.h"
#include "fm_stock_settings.h"

/* Body wiring supplies neutral setting instances and their presentation.
 * The provider asks stock-settings for every read, change, and outcome. */
struct FM_StockActionBinding {
    uint16_t declaration;
    struct FM_SettingRef setting;
    const char *name, *label;
    unsigned int destinations;
    enum FM_ActionType type;
};

bool FM_ActionsAttachStock(struct FM_StockSettings *, const struct FM_StockActionBinding *, size_t);
void FM_ActionsSyncStock(void);

#endif
