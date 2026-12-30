#ifndef FM_STOCK_SETTINGS_XP4_H
#define FM_STOCK_SETTINGS_XP4_H

#include "../../include/fm_stock_settings.h"

/* Stock's word for "the setting's default" where a value is stored or read. */
#define FM_XP4_SETTING_DEFAULT 0x1affffffu

/* Native menu adapters resolve their option tables before entering this
 * platform path. Consumers of stock settings use the neutral service. */
struct FM_Xp4SettingRows {
    unsigned int property, key, native_key;
    unsigned int parent_property, parent_key;
    unsigned int button;
    bool grouped;
    bool direct_setup;
    int (*apply_extension)(unsigned int *);
    /* Writes the stock row apply_extension left in its arguments, past the menu's own hook on
     * setp_apply_row: that hook runs the extension again and would take the stand-in for a choice
     * of its own. Null: setp_apply_row. */
    void (*apply_forwarded)(unsigned int property, unsigned int key);
    /* The row key stock's own list shows for `property` (the table it lists the values in is
     * `shown_table`). A write that stock stores as another value of its conversion table (an ISO
     * AUTO profile) is held when this names the written key. Null: the stored value only. */
    unsigned int (*shown_key)(unsigned int table, unsigned int property);
    unsigned int shown_table;
    /* Optional, for a grouped row: receives the key `property` reads once the parent row is
     * written and before the row's own key is. Stock's parent row selects the row its group
     * holds (FILM SIMULATION's ACROS row takes the filter ACROS remembers, kept in a property
     * that differs by record mode), so this is the row the group held, in every mode. */
    unsigned int *group_held;
    /* Reads the stored value back after the write; stock's setp_effective_get when null. A SET UP
     * preference is read in the mode stock's SET UP menu reads it in, as its page displays it. */
    unsigned int (*read)(unsigned int property);
};

struct FM_Xp4SettingResult {
    enum FM_SettingAdmission admission;
    enum FM_SettingReason reason;
    enum FM_SettingCompletion completion;
    enum FM_SettingFailureState failure;
    bool extension_owns_result;
};

struct FM_Xp4SettingResult FM_StockSettingsXp4ApplyRows(const struct FM_Xp4SettingRows *);
bool FM_StockSettingsXp4Unresolved(unsigned int property, unsigned int button);
bool FM_StockSettingsXp4OnUiTask(void);

bool FM_StockSettingsXp4ApplyRef(unsigned int property, struct FM_SettingRef *);

#endif
