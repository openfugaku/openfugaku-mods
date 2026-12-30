#ifndef FM_STOCK_SETTINGS_EXR2_H
#define FM_STOCK_SETTINGS_EXR2_H

#include <stdbool.h>
#include <stdint.h>
#include "../../include/fm_stock_settings.h"

#define FM_STOCK_SETTINGS_EXR2_NO_KEY UINT32_MAX

bool FM_StockSettingsExr2_codeNumber(unsigned int setting, unsigned int key, int *out);
bool FM_StockSettingsExr2_catalogValue(enum FM_SettingId, uint32_t key, struct FM_SettingValue *);
bool FM_StockSettingsExr2_catalogKey(enum FM_SettingId, struct FM_SettingValue, uint32_t *key);
const char *FM_StockSettingsExr2_qualityName(uint32_t key);
bool FM_StockSettingsExr2_qualityKey(const char *name, uint32_t *out);

/* The assignment button stock's Fn accessors currently select. */
unsigned int FM_StockSettingsExr2_fnButton(void);
unsigned int FM_StockSettingsExr2_fnCurrent(unsigned int setting, unsigned int button);
bool FM_StockSettingsExr2_fnAllows(unsigned int setting, unsigned int button, uint32_t key);
int FM_StockSettingsExr2_fnStatus(unsigned int setting, unsigned int button, uint32_t key);
bool FM_StockSettingsExr2_fnApply(unsigned int setting, unsigned int button, uint32_t key);

void FM_StockSettingsExr2_applied(unsigned int setting, bool in_setup);

uint32_t FM_StockSettingsExr2_lcdCurrent(unsigned int setting);
bool FM_StockSettingsExr2_lcdPreview(unsigned int setting, uint32_t key);
bool FM_StockSettingsExr2_lcdApply(unsigned int setting, uint32_t key);

bool FM_StockSettingsExr2_qualityPreview(unsigned int setting, uint32_t key);
bool FM_StockSettingsExr2_qualityApply(unsigned int setting, uint32_t key);
void FM_StockSettingsExr2_qualityStockShows(unsigned int setting, uint32_t key);
void FM_StockSettingsExr2_qualityStockList(int open);
int FM_StockSettingsExr2_qualityResumed(void);

/* Stock's picker and legacy action descriptors outlive a record request.
 * The adapter keeps menu layout, readback and presentation outside the
 * transaction and posts resume work onto its existing scheduler. */
struct FM_StockSettingsExr2Picker {
    unsigned int setting;
    const void *node, *choice;
    unsigned int fn_role; /* A detached physical Fn picker, or zero. */
};

struct FM_StockSettingsExr2PreviewPort {
    bool (*location)(const void *node, unsigned int *parent, unsigned int *setting);
    bool (*shown)(const void *node, uint32_t value);
    uint32_t (*current)(const void *choice);
    void (*changed)(void);
    void (*schedule)(unsigned int delay_ms);
    void (*committed)(unsigned int setting, int value);
    /* Apply `key` to the live image, with the record machine at rest. False
     * when stock declines. */
    bool (*request)(unsigned int setting, uint32_t key);
};

bool FM_StockSettingsExr2_livePreview(const struct FM_StockSettingsExr2Picker *,
    const struct FM_StockSettingsExr2PreviewPort *, uint32_t key);
bool FM_StockSettingsExr2_liveApply(const struct FM_StockSettingsExr2Picker *,
    const struct FM_StockSettingsExr2PreviewPort *, uint32_t key);
uint32_t FM_StockSettingsExr2_liveCurrent(const struct FM_StockSettingsExr2Picker *,
    const struct FM_StockSettingsExr2PreviewPort *);
bool FM_StockSettingsExr2_liveContext(unsigned int setting);
bool FM_StockSettingsExr2_filmPreviewing(void);
bool FM_StockSettingsExr2_liveBusy(const struct FM_StockSettingsExr2Picker *);
bool FM_StockSettingsExr2_liveReady(unsigned int setting);
void FM_StockSettingsExr2_liveResume(void);
void FM_StockSettingsExr2_liveApplied(unsigned int setting);
bool FM_StockSettingsExr2_liveIsPreview(unsigned int setting);
bool FM_StockSettingsExr2_qualityIsPreview(unsigned int setting);
#ifdef FM_STOCK_SETTINGS_TEST
void FM_StockSettingsExr2_liveReset(void);
#endif

/* Resolve the neutral control against the current picker. The native
 * record machine still owns pending publication and restoration. `button`
 * is the function button's number from 1 for an Fn assignment, else 0. */
uint32_t FM_StockSettingsExr2_current(enum FM_SettingId, uint32_t button, unsigned int setting);
/* Stock applied `setting`: a DRIVE choice made in stock's own DRIVE menu is
 * reported to the observer as a stock user change. */
void FM_StockSettingsExr2_driveApplied(unsigned int setting);
int FM_StockSettingsExr2_dispatchMenu(int event, int argument, int kind, int extra);
bool FM_StockSettingsExr2_change(enum FM_SettingId, uint32_t button, const struct FM_StockSettingsExr2Picker *,
    const struct FM_StockSettingsExr2PreviewPort *, uint32_t key, bool commit);
bool FM_StockSettingsExr2_actionReady(unsigned int setting);
void FM_StockSettingsExr2_resumeRestore(const struct FM_StockSettingsExr2PreviewPort *);
bool FM_StockSettingsExr2_deferCancel(struct FM_StockSettings *, FM_SettingPreview,
    const struct FM_StockSettingsExr2PreviewPort *);

#endif
