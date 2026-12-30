#ifndef FM_STOCK_SETTINGS_PROVIDER_H
#define FM_STOCK_SETTINGS_PROVIDER_H

#include "../fm_stock_settings.h"

/* The platform part the body's wiring selects defines these functions and
 * struct FM_StockSettings. The service calls them by name, so the link keeps
 * only the operations some caller in the image uses. The service has already
 * checked the reference and the description's support for the operation. */
struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *,
    const struct FM_StockSetting *);
struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *,
    struct FM_SettingRef);
enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *, struct FM_SettingRef,
    enum FM_SettingReadContext, struct FM_SettingRead *);
/* Without availability the provider leaves the choice's availability zero and
 * does not ask stock's row query. */
enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingRevision, size_t index, struct FM_SettingChoice *, bool availability);
struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *, struct FM_SettingRef,
    struct FM_SettingSelection);
struct FM_SettingRequest FM_StockSettings_providerRestorePreference(struct FM_StockSettings *,
    struct FM_SettingRef, struct FM_SettingSelection);
bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *, FM_SettingToken, struct FM_SettingOutcome *);
struct FM_SettingRequest FM_StockSettings_providerBeginPreview(struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingPreview *);
struct FM_SettingRequest FM_StockSettings_providerPreview(struct FM_StockSettings *, FM_SettingPreview,
    struct FM_SettingSelection, bool commit);
struct FM_SettingRequest FM_StockSettings_providerCancelPreview(struct FM_StockSettings *, FM_SettingPreview);
enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *, struct FM_SettingRef,
    const struct FM_SettingRuleRequest *);
enum FM_SettingReason FM_StockSettings_providerRelabel(struct FM_StockSettings *, struct FM_SettingRef,
    struct FM_SettingSelection, const struct FM_SettingPresentation *);
enum FM_SettingReason FM_StockSettings_providerEnroll(struct FM_StockSettings *, struct FM_SettingRef,
    FM_SettingOwner, const struct FM_SettingChoice *);
bool FM_StockSettings_providerObserve(struct FM_StockSettings *, const struct FM_SettingObserver *);
int FM_StockSettings_providerNativeAvailability(const struct FM_StockSettings *, unsigned int setting,
    uint32_t key);
void FM_StockSettings_providerPresenterShows(struct FM_StockSettings *, struct FM_SettingRef, uint32_t key);
void FM_StockSettings_providerPresenterList(struct FM_StockSettings *, struct FM_SettingRef, bool open);
bool FM_StockSettings_providerPresenterResumed(const struct FM_StockSettings *, struct FM_SettingRef);

/* Shared service code a provider may call. */
bool FM_StockSettingsSameRef(struct FM_SettingRef, struct FM_SettingRef);
enum FM_SettingReason FM_StockSettingsCheckSelection(const struct FM_StockSettings *,
    struct FM_SettingRef, struct FM_SettingSelection, struct FM_SettingChoice *);

#endif
