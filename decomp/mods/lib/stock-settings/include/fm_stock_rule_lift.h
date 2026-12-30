#ifndef FM_STOCK_RULE_LIFT_H
#define FM_STOCK_RULE_LIFT_H

#include "fm_event.h"
#include "fm_stock_settings.h"

/* Stock is about to apply one of its own rules to a setting. A subscriber sets
 * `*lifted` to have the setting resolved as if the rule did not exist; stock's
 * other restrictions, the caller's values and the other settings are left as
 * they are. Delivered every time stock resolves the setting, and only by a body
 * whose part has that rule located. */
struct FM_StockRuleLift {
    enum FM_SettingId setting;
    enum FM_SettingStockRule rule;
    bool *lifted;
};
FM_EVENT(FM_StockRuleLift, FM_EVENT_TASK, "stock setting resolver", 0, 0);

/* True on a body whose part delivers FM_StockRuleLift for this rule. A body
 * with the rule not located defines no answer: a feature that needs the lift
 * is unavailable there. */
bool FM_StockSettings_liftsRule(enum FM_SettingId setting, enum FM_SettingStockRule rule);

#endif
