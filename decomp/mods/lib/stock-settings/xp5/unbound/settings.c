/* X-Processor 5 stock settings, no setting bound.
 *
 * The service (../../stock_settings.c) calls these functions by name, so an
 * image that links it needs a platform part even when nothing in the image
 * asks the service anything. This part binds no setting: the description
 * says every operation is unsupported, so the service answers each request
 * itself and never reaches the operations below, and the values returned
 * here are what the service returned before the provider functions existed
 * when a platform part had no callback for the operation.
 * struct FM_StockSettings stays incomplete and FM_StockSettingsBody() is not
 * defined: no caller in a wiring that selects this part asks for either. A
 * part that binds settings replaces this one in the wiring. */
#include "../../include/target/fm_stock_settings_provider.h"

#include <string.h> /* the compiler lowers a zeroed description to memset */

struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{ (void)settings; (void)setting; return (struct FM_SettingDescription){0}; }

struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{ (void)settings; (void)ref; return (struct FM_SettingDescription){0}; }

enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, enum FM_SettingReadContext context, struct FM_SettingRead *out)
{ (void)settings; (void)ref; (void)context; (void)out; return FM_SETTING_READ_DENIED; }

enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool availability)
{ (void)settings; (void)ref; (void)revision; (void)index; (void)out; (void)availability;
  return FM_SETTING_READ_DENIED; }

enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{ (void)settings; (void)ref; (void)request; return FM_SETTING_OPERATION_UNSUPPORTED; }
