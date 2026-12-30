#ifndef FM_STOCK_SETTINGS_EXR2_PROVIDER_H
#define FM_STOCK_SETTINGS_EXR2_PROVIDER_H

#include "../include/target/fm_stock_settings_provider.h"

/* The EXR II service state. Which settings exist is the body's generated
 * facts, fixed when the image is built; this holds only what changes while
 * the camera runs. */
struct FM_StockSettings {
    struct FM_SettingOutcome outcomes[8];
    FM_SettingToken last_token;
    FM_SettingPreview preview, next_preview;
    const struct FM_StockSetting *preview_setting;
    uint32_t preview_opening;
    struct FM_SettingChoice quality_extra[8];
    char quality_extra_name[8][64], quality_extra_stand_in[8][64];
    unsigned int quality_extra_count;
    bool quality_unresolved;
    bool size_unresolved;
    bool aspect_unresolved;
    bool tele_unresolved;
    uint32_t fn_unresolved;
    struct FM_SettingChoice photometry_extra[2];
    char photometry_extra_name[2][64];
    FM_SettingOwner photometry_hide_owner[2];
    unsigned int photometry_extra_count;
    bool photometry_unresolved;
    bool wb_unresolved;
    bool kelvin_unresolved;
    bool shift_unresolved[2];
    bool sharpness_unresolved;
    bool nr_unresolved;
    bool tone_unresolved[3];
    bool interval_count_unresolved;
    bool dr_unresolved[2];
    bool iso_unresolved[3];
    bool iso_auto_unresolved[3][3][3];
    uint32_t profile_unresolved;
};

/* Stock DRIVE from the body's generated DRIVE facts (drive.c). Apply
 * completes before it returns; stock's own DRIVE choices reach the observer. */
struct FM_SettingDescription FM_StockSettingsExr2_driveDescribe(void);
enum FM_SettingReadResult FM_StockSettingsExr2_driveRead(enum FM_SettingReadContext, struct FM_SettingRead *);
enum FM_SettingReadResult FM_StockSettingsExr2_driveChoice(FM_SettingRevision, size_t, struct FM_SettingChoice *);
enum FM_SettingReason FM_StockSettingsExr2_driveApply(struct FM_SettingSelection, bool *committed);
void FM_StockSettingsExr2_driveObserve(const struct FM_SettingObserver *);

#endif
