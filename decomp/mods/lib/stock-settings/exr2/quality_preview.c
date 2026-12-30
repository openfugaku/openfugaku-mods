/* X70 1.10: IMAGE QUALITY previewed on its row's rocker, as stock's own
 * dial step does. A step applies the choice at the setting and publishes the
 * record settings stock's menu transaction publishes; ending the preview
 * puts back the key the row opened with, and a commit leaves the chosen one. */
#include "fm_stock_settings_exr2.h"
#include "fm_stock_action_facts.h"
#include "api.h"

extern unsigned int ui_setting_current_value(unsigned int setting);

/* The key the row opened with, restored when BACK discards its preview. */
static uint32_t FM_StockSettingsExr2_qualityEntry;
static unsigned int FM_StockSettingsExr2_qualityEntrySetting;
static int FM_StockSettingsExr2_qualityPreviewing;
static volatile unsigned int FM_StockSettingsExr2_qualityApplyingPreview;
bool FM_StockSettingsExr2_qualityIsPreview(unsigned int setting)
{ return setting == FM_STOCK_SETTING_QUALITY && __sync_val_compare_and_swap(&FM_StockSettingsExr2_qualityApplyingPreview, 0, 0); }

static void FM_StockSettingsExr2_qualityApplyPreview(unsigned int setting, uint32_t key)
{
    __sync_lock_test_and_set(&FM_StockSettingsExr2_qualityApplyingPreview, 1);
    ui_apply_setting(setting, key);
    __sync_lock_release(&FM_StockSettingsExr2_qualityApplyingPreview);
}
/* The option the last preview ended on, until stock's own list shows it or
 * another preview or commit begins; and whether stock's list resumed it. */
static uint32_t FM_StockSettingsExr2_qualityEndedKey = FM_STOCK_SETTINGS_EXR2_NO_KEY;
static volatile unsigned int FM_StockSettingsExr2_qualityResumedByStock;

static uint32_t FM_StockSettingsExr2_qualityCurrent(unsigned int setting)
{
    return (uint32_t)ui_setting_current_value(setting);
}

/* Stock C_MENU's record-parameter transaction saves the electronic zoom
 * snapshot (0x0103eb9c), then publishes focus preferences (0x0104bd54). */
static void FM_StockSettingsExr2_qualityPublishRecord(void)
{
    ui_save_electronic_zoom_setting2c6_and_snapshot888();
    ui_apply_record_focus_preferences();
}

/* Refused while a record parameter change is pending: the gate stock's own
 * key handlers use (0x009050d0). */
static int FM_StockSettingsExr2_qualityPending(void)
{
    return ui_record_parameter_has_pending_change(0) != 0;
}

static int FM_StockSettingsExr2_qualityStep(unsigned int setting, uint32_t key)
{
    if (setting != FM_STOCK_SETTING_QUALITY || FM_StockSettingsExr2_qualityPending()) return 0;
    FM_StockSettingsExr2_qualityApplyPreview(setting, key);
    ui_input_swap_state(0);
    FM_StockSettingsExr2_qualityPublishRecord();
    return 1;
}

/* BACK discards the preview at the setting, then cancels the record
 * transaction: the zoom position goes back before the record publishes. */
static int FM_StockSettingsExr2_qualityRestore(unsigned int setting, uint32_t key)
{
    if (setting != FM_STOCK_SETTING_QUALITY || FM_StockSettingsExr2_qualityPending()) return 0;
    FM_StockSettingsExr2_qualityApplyPreview(setting, key);
    ui_input_swap_state(0);
    ui_reset_and_save_electronic_zoom_position(1);
    FM_StockSettingsExr2_qualityPublishRecord();
    return 1;
}

bool FM_StockSettingsExr2_qualityPreview(unsigned int setting, uint32_t key)
{
    if (setting != FM_STOCK_SETTING_QUALITY) return false;
    if (key == FM_STOCK_SETTINGS_EXR2_NO_KEY) {
        if (!FM_StockSettingsExr2_qualityPreviewing) return true;
        uint32_t ended = FM_StockSettingsExr2_qualityCurrent(setting);
        if (!FM_StockSettingsExr2_qualityRestore(setting, FM_StockSettingsExr2_qualityEntry))
            return false;
        FM_StockSettingsExr2_qualityPreviewing = 0;
        __sync_lock_test_and_set(&FM_StockSettingsExr2_qualityResumedByStock, 0);
        FM_StockSettingsExr2_qualityEndedKey = ended;
        return true;
    }
    FM_StockSettingsExr2_qualityEndedKey = FM_STOCK_SETTINGS_EXR2_NO_KEY;
    if (FM_StockSettingsExr2_qualityPreviewing && FM_StockSettingsExr2_qualityEntrySetting == setting) {
        /* Choosing the key the row already shows changes nothing. */
        if (key == FM_StockSettingsExr2_qualityCurrent(setting)) return true;
        return FM_StockSettingsExr2_qualityStep(setting, key);
    }
    {
        /* The first step opens the preview at the key the row shows; the
         * key it already shows has nothing to preview. */
        uint32_t entry = FM_StockSettingsExr2_qualityCurrent(setting);
        if (key == entry) return true;
        if (!FM_StockSettingsExr2_qualityStep(setting, key)) return false;
        FM_StockSettingsExr2_qualityEntry = entry;
        FM_StockSettingsExr2_qualityEntrySetting = setting;
        FM_StockSettingsExr2_qualityPreviewing = 1;
        return true;
    }
}

/* OK commits the key, and stock's menu then publishes the record for an
 * applied IMAGE QUALITY. */
bool FM_StockSettingsExr2_qualityApply(unsigned int setting, uint32_t key)
{
    if (setting != FM_STOCK_SETTING_QUALITY || FM_StockSettingsExr2_qualityPending())
        return false;
    FM_StockSettingsExr2_qualityPreviewing = 0;
    __sync_lock_test_and_set(&FM_StockSettingsExr2_qualityResumedByStock, 0);
    FM_StockSettingsExr2_qualityEndedKey = FM_STOCK_SETTINGS_EXR2_NO_KEY;
    ui_apply_setting(setting, key);
    ui_input_swap_state(0);
#if FM_STOCK_QUALITY_NAME_COUNT
    FM_StockSettingsExr2_qualityPublishRecord();
#endif
    return true;
}

void FM_StockSettingsExr2_qualityStockShows(unsigned int setting, uint32_t key)
{
    uint32_t ended = FM_StockSettingsExr2_qualityEndedKey;
    FM_StockSettingsExr2_qualityEndedKey = FM_STOCK_SETTINGS_EXR2_NO_KEY;
    if (setting != FM_STOCK_SETTING_QUALITY || ended == FM_STOCK_SETTINGS_EXR2_NO_KEY || key != ended) return;
    /* The entry key and its setting are still the ended preview's. */
    FM_StockSettingsExr2_qualityApplyPreview(setting, key);
    FM_StockSettingsExr2_qualityPreviewing = 1;
    __sync_lock_test_and_set(&FM_StockSettingsExr2_qualityResumedByStock, 1);
}

void FM_StockSettingsExr2_qualityStockList(int open)
{
    if (open || !__sync_val_compare_and_swap(&FM_StockSettingsExr2_qualityResumedByStock, 0, 0)) return;
    __sync_lock_test_and_set(&FM_StockSettingsExr2_qualityResumedByStock, 0);
    FM_StockSettingsExr2_qualityPreviewing = 0;
}

int FM_StockSettingsExr2_qualityResumed(void)
{
    return (int)__sync_val_compare_and_swap(&FM_StockSettingsExr2_qualityResumedByStock, 0, 0);
}
