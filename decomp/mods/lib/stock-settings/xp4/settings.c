#include "fm_stock_settings_xp4.h"
#include "../include/target/fm_stock_settings_provider.h"

#include <string.h>

extern volatile unsigned char ui_mode;
extern unsigned int setp_effective_get(unsigned int property);
extern int menucom_request(unsigned int property, unsigned int item);
extern const unsigned int *const setp_conv_tables[];

enum { REC_UI_MODE = 3, LAST_SETUP_UI_MODE = 6, MENUCOM_DISABLED = 2, MENUCOM_HIDDEN = 3, OUTCOME_COUNT = 8,
    NO_STOCK_KEY = 0x7ffffffeu };
static const FM_SettingRevision stock_revision = 1;

struct Xp4Choice {
    uint32_t key;
    const char *name, *caption;
    uint32_t description, artwork;
    enum FM_SettingValueForm form;
    int32_t number;
    unsigned int property, parent_key;
    bool grouped;
};

struct Xp4Binding {
    const struct FM_StockSetting *setting;
    unsigned int property;
    const struct Xp4Choice *choices;
    size_t count;
    bool apply;
    unsigned int value_forms, ordered_forms;
    enum FM_SettingValueForm conversion_form;
};

/* Every setting is defined; a binding names its setting, so only the bound
 * settings and those callers name link. */
#define XP4_SETTING(name) FM_STOCK_SETTING_DEFINE(name, 0)
FM_STOCK_SETTINGS(XP4_SETTING)
#undef XP4_SETTING

#include "fm_stock_settings_bindings.generated.h"

struct FM_StockSettings {
    struct FM_SettingObserver observer;
    struct FM_SettingOutcome outcome[OUTCOME_COUNT];
    FM_SettingToken last;
};

static struct FM_StockSettings service;


static const struct Xp4Binding *binding_for(enum FM_SettingId id)
{
    for (size_t i = 0; i < sizeof bindings / sizeof *bindings; ++i)
        if (bindings[i].setting->id == id)
            return &bindings[i];
    return NULL;
}

/* Conversion rows are four words and terminate with four all-ones words.
 * Keep the native row key even when a row carries the unavailable sentinel. */
static bool conversion_choice(const struct Xp4Binding *binding, size_t index,
    struct Xp4Choice *choice, size_t *count)
{
    const unsigned int *table = setp_conv_tables[binding->property];
    size_t total = 0;
    if (!table) return false;
    for (unsigned int key = 0; key < 48; ++key) {
        const unsigned int *row = table + key * 4;
        bool end16 = row[0] == 0xffffu && row[1] == 0xffffu && row[2] == 0xffffu && row[3] == 0xffffu;
        bool end32 = row[0] == 0xffffffffu && row[1] == 0xffffffffu && row[2] == 0xffffffffu && row[3] == 0xffffffffu;
        if (end16 || end32) {
            if (count) *count = total;
            return choice && index < total;
        }
        if (row[3] == NO_STOCK_KEY) continue;
        if (choice && total == index)
            *choice = (struct Xp4Choice){.key = key, .caption = "", .form = binding->conversion_form,
                .number = (int32_t)row[3], .property = binding->property};
        ++total;
    }
    if (count) *count = 0;
    return false;
}

static size_t choice_count(const struct Xp4Binding *binding)
{
    size_t count = 0;
    if (binding->choices) return binding->count;
    (void)conversion_choice(binding, 0, NULL, &count);
    return count;
}

static bool get_choice(const struct Xp4Binding *binding, size_t index, struct Xp4Choice *out)
{
    if (binding->choices) {
        if (index >= binding->count) return false;
        *out = binding->choices[index];
        return true;
    }
    return conversion_choice(binding, index, out, NULL);
}

struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{
    (void)settings;
    struct FM_SettingDescription result = {0};
    const struct Xp4Binding *binding = binding_for(setting->id);
    if (binding) {
        for (size_t op = 0; op < FM_SETTING_OPERATION_COUNT; ++op)
            result.support[op] = FM_SETTING_UNSUPPORTED;
        result.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
        result.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
        result.selected_read = true;
        result.value_forms = binding->value_forms;
        result.ordered_forms = binding->ordered_forms;
    }
    if (binding && binding->apply) {
        result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
        result.support[FM_SETTING_REPORT_CHANGES] = FM_SETTING_SUPPORTED;
        result.change_coverage = FM_SETTING_MOD_APPLY;
        result.witness = FM_SETTING_WITNESS_STORED |
            (ui_mode == REC_UI_MODE ? FM_SETTING_WITNESS_SHOOTING : 0);
    }
    return result;
}

struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{
    if (ref.instance == FM_SETTING_LIVE || !binding_for(ref.setting->id))
        return FM_StockSettings_providerDescribe(settings, ref.setting);
    struct FM_SettingDescription result = {0};
    for (size_t op = 0; op < FM_SETTING_OPERATION_COUNT; ++op)
        result.support[op] = FM_SETTING_UNSUPPORTED;
    return result;
}

enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    (void)settings;
    const struct Xp4Binding *binding = binding_for(ref.setting->id);
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return FM_SETTING_READ_INVALID;
    if (mode != FM_SETTING_UI_READ || ui_mode < REC_UI_MODE || ui_mode > LAST_SETUP_UI_MODE || !FM_StockSettingsXp4OnUiTask())
        return FM_SETTING_READ_DENIED;
    uint32_t key = setp_effective_get(binding->property);
    *out = (struct FM_SettingRead){
        .revision = stock_revision,
        .choice_count = choice_count(binding),
        .availability = {.requested_shown = true, .shown = true, .allowed = key != NO_STOCK_KEY},
        .unresolved = FM_StockSettingsXp4Unresolved(binding->property, 0),
    };
    for (size_t i = 0; i < out->choice_count; ++i) {
        struct Xp4Choice option;
        if (!get_choice(binding, i, &option)) continue;
        if ((!option.grouped && option.key == key) ||
            (option.grouped && (option.parent_key == key || option.key == key) &&
             setp_effective_get(option.property) == option.key)) {
            out->selected = option.key;
            out->has_selected = true;
            if (option.grouped)
                out->unresolved |= FM_StockSettingsXp4Unresolved(option.property, 0);
            break;
        }
    }
    return FM_SETTING_READ_OK;
}

enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool with_availability)
{
    (void)settings;
    const struct Xp4Binding *binding = binding_for(ref.setting->id);
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return FM_SETTING_READ_INVALID;
    if (ui_mode < REC_UI_MODE || ui_mode > LAST_SETUP_UI_MODE || !FM_StockSettingsXp4OnUiTask())
        return FM_SETTING_READ_DENIED;
    if (revision != stock_revision)
        return FM_SETTING_READ_STALE;
    struct Xp4Choice selected;
    if (!get_choice(binding, index, &selected)) return FM_SETTING_READ_INVALID;
    const struct Xp4Choice *native = &selected;
    int availability = with_availability ? menucom_request(native->property, native->key) : MENUCOM_DISABLED;
    bool shown = availability != MENUCOM_HIDDEN;
    *out = (struct FM_SettingChoice){
        .key = native->key,
        .saved_name = native->name,
        .value = {.form = native->form},
        .availability = {.requested_shown = with_availability && shown, .shown = with_availability && shown,
            .allowed = availability != MENUCOM_DISABLED},
        .presentation = {
            .description = {.resource = native->description},
            .menu_artwork = native->artwork,
        },
    };
    if (native->form == FM_SETTING_NAME)
        out->value.name = native->name;
    else if (native->form == FM_SETTING_FILM_NAME)
        out->value.film = native->name;
    else
        out->value.number = native->number;
    size_t length = strlen(native->caption);
    if (length >= sizeof out->presentation.caption.utf8)
        length = sizeof out->presentation.caption.utf8 - 1;
    memcpy(out->presentation.caption.utf8, native->caption, length);
    return FM_SETTING_READ_OK;
}

struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *xp4, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{
    const struct Xp4Binding *binding = binding_for(ref.setting->id);
    struct Xp4Choice selected;
    bool found = false;
    for (size_t i = 0, count = choice_count(binding); i < count; ++i)
        if (get_choice(binding, i, &selected) && selected.key == selection.key) { found = true; break; }
    if (!found) return (struct FM_SettingRequest){FM_SETTING_REJECTED, FM_SETTING_INVALID_CHOICE, 0};
    const struct FM_Xp4SettingRows rows = {
        .property = selected.property,
        .key = selection.key,
        .native_key = selection.key,
        .parent_property = binding->property,
        .parent_key = selected.parent_key,
        .grouped = selected.grouped,
        .direct_setup = true,
    };
    struct FM_Xp4SettingResult applied = FM_StockSettingsXp4ApplyRows(&rows);
    if (applied.admission != FM_SETTING_ACCEPTED)
        return (struct FM_SettingRequest){applied.admission, applied.reason, 0};
    FM_SettingToken token = ++xp4->last;
    xp4->outcome[token % OUTCOME_COUNT] =
        (struct FM_SettingOutcome){applied.completion, applied.failure, FM_SETTING_SAVE_NONE};
    if (applied.completion == FM_SETTING_COMMITTED && xp4->observer.changed) {
        struct FM_SettingValue value = {0};
        for (size_t i = 0, count = choice_count(binding); i < count; ++i) {
            struct Xp4Choice option;
            if (get_choice(binding, i, &option) && option.key == selection.key) {
                value.form = option.form;
                if (value.form == FM_SETTING_NAME) value.name = option.name;
                else if (value.form == FM_SETTING_FILM_NAME) value.film = option.name;
                else value.number = option.number;
            }
        }
        struct FM_SettingChange notice = {ref, value, FM_SETTING_MOD_APPLY, 0};
        xp4->observer.changed(xp4->observer.context, &notice);
    }
    return (struct FM_SettingRequest){FM_SETTING_ACCEPTED, FM_SETTING_REASON_NONE, token};
}

bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *xp4, FM_SettingToken token,
    struct FM_SettingOutcome *out)
{
    if (!token || token > xp4->last || xp4->last - token >= OUTCOME_COUNT)
        return false;
    *out = xp4->outcome[token % OUTCOME_COUNT];
    return true;
}

bool FM_StockSettings_providerObserve(struct FM_StockSettings *xp4, const struct FM_SettingObserver *observer)
{
    xp4->observer = *observer;
    return true;
}

/* The description refuses everything else, so the service never asks. */
static struct FM_SettingRequest unsupported(void)
{
    return (struct FM_SettingRequest){FM_SETTING_REJECTED, FM_SETTING_OPERATION_UNSUPPORTED, 0};
}
struct FM_SettingRequest FM_StockSettings_providerRestorePreference(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{ (void)settings; (void)ref; (void)selection; return unsupported(); }
struct FM_SettingRequest FM_StockSettings_providerBeginPreview(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingPreview *session)
{ (void)settings; (void)ref; (void)session; return unsupported(); }
struct FM_SettingRequest FM_StockSettings_providerPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session, struct FM_SettingSelection selection, bool commit)
{ (void)settings; (void)session; (void)selection; (void)commit; return unsupported(); }
struct FM_SettingRequest FM_StockSettings_providerCancelPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session)
{ (void)settings; (void)session; return unsupported(); }
enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{ (void)settings; (void)ref; (void)request; return FM_SETTING_OPERATION_UNSUPPORTED; }
enum FM_SettingReason FM_StockSettings_providerRelabel(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{ (void)settings; (void)ref; (void)selection; (void)presentation; return FM_SETTING_OPERATION_UNSUPPORTED; }
enum FM_SettingReason FM_StockSettings_providerEnroll(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingOwner owner, const struct FM_SettingChoice *choice)
{ (void)settings; (void)ref; (void)owner; (void)choice; return FM_SETTING_OPERATION_UNSUPPORTED; }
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

struct FM_StockSettings *FM_StockSettingsBody(void)
{
    return &service;
}

bool FM_StockSettingsXp4ApplyRef(unsigned int property, struct FM_SettingRef *ref)
{
    for (size_t i = 0; i < sizeof bindings / sizeof *bindings; ++i) {
        if (bindings[i].property == property && bindings[i].apply) {
            *ref = (struct FM_SettingRef){bindings[i].setting, FM_SETTING_LIVE, 0, 0};
            return true;
        }
    }
    return false;
}
