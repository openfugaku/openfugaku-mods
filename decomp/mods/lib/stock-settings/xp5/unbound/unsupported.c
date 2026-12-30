#include "../../include/target/fm_stock_settings_provider.h"

#include <string.h> /* the compiler lowers a zeroed description to memset */

static struct FM_SettingRequest unsupported(void)
{
    return (struct FM_SettingRequest){FM_SETTING_REJECTED, FM_SETTING_OPERATION_UNSUPPORTED, 0};
}

struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{ (void)settings; (void)ref; (void)selection; return unsupported(); }

struct FM_SettingRequest FM_StockSettings_providerRestorePreference(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{ (void)settings; (void)ref; (void)selection; return unsupported(); }

bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *settings, FM_SettingToken token,
    struct FM_SettingOutcome *out)
{ (void)settings; (void)token; (void)out; return false; }

struct FM_SettingRequest FM_StockSettings_providerBeginPreview(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingPreview *session)
{ (void)settings; (void)ref; (void)session; return unsupported(); }

struct FM_SettingRequest FM_StockSettings_providerPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session, struct FM_SettingSelection selection, bool commit)
{ (void)settings; (void)session; (void)selection; (void)commit; return unsupported(); }

struct FM_SettingRequest FM_StockSettings_providerCancelPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session)
{ (void)settings; (void)session; return unsupported(); }

enum FM_SettingReason FM_StockSettings_providerRelabel(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{ (void)settings; (void)ref; (void)selection; (void)presentation; return FM_SETTING_OPERATION_UNSUPPORTED; }

enum FM_SettingReason FM_StockSettings_providerEnroll(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingOwner owner, const struct FM_SettingChoice *choice)
{ (void)settings; (void)ref; (void)owner; (void)choice; return FM_SETTING_OPERATION_UNSUPPORTED; }

bool FM_StockSettings_providerObserve(struct FM_StockSettings *settings, const struct FM_SettingObserver *observer)
{ (void)settings; (void)observer; return false; }

int FM_StockSettings_providerNativeAvailability(const struct FM_StockSettings *settings, unsigned int setting,
    uint32_t key)
{ (void)settings; (void)setting; (void)key; return -1; }

void FM_StockSettings_providerPresenterShows(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    uint32_t key)
{ (void)settings; (void)ref; (void)key; }

void FM_StockSettings_providerPresenterList(struct FM_StockSettings *settings, struct FM_SettingRef ref, bool open)
{ (void)settings; (void)ref; (void)open; }

bool FM_StockSettings_providerPresenterResumed(const struct FM_StockSettings *settings, struct FM_SettingRef ref)
{ (void)settings; (void)ref; return false; }
