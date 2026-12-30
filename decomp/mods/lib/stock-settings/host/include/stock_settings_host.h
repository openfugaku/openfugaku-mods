#ifndef FM_STOCK_SETTINGS_HOST_H
#define FM_STOCK_SETTINGS_HOST_H

#include "../../include/target/fm_stock_settings_provider.h"

/* The first member of struct HostStockSettings; the provider functions find the
 * host from it. */
struct FM_StockSettings {
    unsigned char host;
};

enum HostExecution {
    HOST_UI,
    HOST_STARTUP,
    HOST_WORK,
};

enum HostCell {
    HOST_LIVE,
    HOST_ISO,
    HOST_FN1,
    HOST_FN2,
    HOST_BANK,
    HOST_BRACKET_FIRST,
    HOST_BRACKET_SECOND,
    HOST_BRACKET_THIRD,
    HOST_BRACKET_FOURTH,
    HOST_BRACKET_FIFTH,
    HOST_BRACKET_SIXTH,
    HOST_ISO_BASE1, HOST_ISO_BASE2, HOST_ISO_BASE3,
    HOST_ISO_MAX1, HOST_ISO_MAX2, HOST_ISO_MAX3,
    HOST_ISO_SHUTTER1, HOST_ISO_SHUTTER2, HOST_ISO_SHUTTER3,
    HOST_HIGHLIGHT,
    HOST_SIZE, HOST_ASPECT,
    HOST_WB,
    HOST_WB_KELVIN,
    HOST_WB_RED,
    HOST_WB_BLUE,
    HOST_CELL_COUNT,
};

enum HostWorkKind {
    HOST_APPLY,
    HOST_PREVIEW,
    HOST_PREVIEW_COMMIT,
};

enum HostPublication {
    HOST_WITNESSED,
    HOST_RESTORE_PENDING,
    HOST_RESTORED,
    HOST_UNRESOLVED,
};

struct HostValue {
    uint32_t selected, working, processing, persisted, published;
    bool selected_present;
    uint64_t owner;
};

struct HostWork {
    struct FM_SettingRef ref;
    struct FM_SettingSelection choice;
    struct HostValue before, before_red, before_blue, before_peer;
    FM_SettingRevision peer_revision;
    enum HostCell peer_cell;
    enum HostWorkKind kind;
    enum HostCell cell;
    FM_SettingToken token;
    bool handed_to_stock;
};

struct HostSettingRule {
    enum FM_SettingRule rule;
    enum FM_SettingStockRule stock_rule;
    struct FM_SettingRef ref;
    FM_SettingOwner owner;
    uint32_t key;
    bool choice_only;
    struct FM_SettingText reason;
    uint32_t artwork;
    char choice_name[64];
};

struct HostStockSettings {
    struct FM_StockSettings service;
    struct FM_SettingChoice films[6];
    size_t film_count;
    FM_SettingRevision revision;
    FM_SettingRevision picker_revision;
    FM_SettingRevision shape_revision[2];
    struct HostValue value[HOST_CELL_COUNT];
    struct HostWork work;
    struct HostSettingRule rules[8];
    struct FM_SettingObserver observer;
    struct FM_SettingOutcome outcomes[32];
    FM_SettingToken last;
    FM_SettingToken pending_save;
    enum HostCell save_cell;
    uint32_t save_snapshot, save_red, save_blue, save_peer;
    enum HostCell save_peer_cell;
    bool save_wb_group, save_shape_group;
    struct FM_SettingRef preview_ref;
    struct HostValue preview_opening;
    FM_SettingPreview preview;
    uint64_t next_preview, bank_session;
    unsigned int selector, unresolved;
    bool picker_open, blocked, can_lift, catalog, defer_save, ordered;
    enum HostExecution execution;
};

void HostStockSettingsInit(struct HostStockSettings *);
void HostStockSettingsPicker(struct HostStockSettings *, bool);
struct FM_SettingRequest HostStockSettingsNativePickerApply(struct HostStockSettings *, uint32_t);
void HostStockSettingsReplaceFilm(struct HostStockSettings *, struct FM_SettingChoice);
bool HostStockSettingsDispatch(struct HostStockSettings *);
void HostStockSettingsComplete(struct HostStockSettings *, enum HostPublication);
void HostStockSettingsFinishSave(struct HostStockSettings *, bool);
void HostStockSettingsNative(struct HostStockSettings *, struct FM_SettingRef, uint32_t,
    enum FM_SettingProvenance, uint64_t recall_identity);
bool HostStockSettingsBootChoice(struct HostStockSettings *, const char *);
uint32_t HostStockSettingsPersistence(const struct HostStockSettings *, enum HostCell);

#endif
