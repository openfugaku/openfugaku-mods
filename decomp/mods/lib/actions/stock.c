#include "fm_actions_stock.h"
#include "stock_source.h"

#include <string.h>

static struct FM_StockSettings *settings;
static const struct FM_StockActionBinding *bindings;
static size_t binding_count;

static FM_ActionToken applying;
static FM_SettingToken request;
static FM_ActionSession restoring;
static FM_SettingPreview preview;
static bool detached, cleaning, syncing;
static enum FM_ActionCompletion detached_result;
/* An extension route applies its native key through stock first; the
 * extender takes the token once stock has committed that key. */
static const struct FM_ActionExtender *extending;
static struct FM_ActionRef extending_ref;
static uint32_t extending_key;
static char caption[48];

static struct FM_ActionRef action_ref(const struct FM_StockActionBinding *binding)
{
    return (struct FM_ActionRef){binding->declaration, binding->setting.target};
}

static const struct FM_StockActionBinding *binding_for(struct FM_ActionRef ref)
{
    for (size_t i = 0; i < binding_count; ++i) {
        const struct FM_ActionRef candidate = action_ref(&bindings[i]);
        if (candidate.declaration == ref.declaration && candidate.instance == ref.instance)
            return &bindings[i];
    }
    return NULL;
}

static bool read(const struct FM_StockActionBinding *binding, struct FM_SettingRead *out)
{
    return binding && FM_StockSettingsRead(settings, binding->setting, FM_SETTING_UI_READ, out)
        == FM_SETTING_READ_OK;
}

bool FM_StockActions_valid(struct FM_ActionRef ref)
{
    return binding_for(ref) != NULL;
}

const char *FM_StockActions_name(struct FM_ActionRef ref)
{
    const struct FM_StockActionBinding *binding = binding_for(ref);
    return binding ? binding->name : NULL;
}

bool FM_StockActions_enabled(struct FM_ActionRef ref)
{
    const struct FM_StockActionBinding *binding = binding_for(ref);
    return binding && FM_StockSettingsAvailable(settings, binding->setting);
}

struct FM_ActionRef FM_StockActions_next(struct FM_ActionRef after, unsigned int destinations)
{
    for (size_t i = 0; i < binding_count; ++i) {
        const struct FM_ActionRef ref = action_ref(&bindings[i]);
        if ((ref.declaration > after.declaration ||
             (ref.declaration == after.declaration && ref.instance > after.instance)) &&
            (!destinations || (bindings[i].destinations & destinations)))
            return ref;
    }
    return (struct FM_ActionRef){0};
}

bool FM_StockActions_describe(struct FM_ActionRef ref, struct FM_ActionDescription *out)
{
    const struct FM_StockActionBinding *binding = binding_for(ref);
    struct FM_SettingRead snapshot;
    if (!read(binding, &snapshot))
        return false;
    const struct FM_SettingDescription spec = FM_StockSettingsDescribeRef(settings, binding->setting);
    *out = (struct FM_ActionDescription){
        .type = binding->type, .enabled = snapshot.availability.allowed && !snapshot.unresolved,
        .label = {.utf8 = binding->label}, .destinations = binding->destinations,
        .revision = snapshot.revision, .option_count = snapshot.choice_count,
        .current = snapshot.has_selected ? snapshot.selected : FM_ACTION_NO_KEY,
        .busy = applying || restoring, .previews = spec.preview_qualified,
    };
    return true;
}

bool FM_StockActions_option(struct FM_ActionRef ref, FM_ActionRevision revision, size_t index,
    struct FM_ActionChoice *out)
{
    const struct FM_StockActionBinding *binding = binding_for(ref);
    struct FM_SettingChoice choice;
    if (!binding || FM_StockSettingsChoice(settings, binding->setting, revision, index, &choice)
        != FM_SETTING_READ_OK)
        return false;
    memcpy(caption, choice.presentation.caption.utf8, sizeof caption);
    caption[sizeof caption - 1] = 0;
    *out = (struct FM_ActionChoice){.key = choice.key, .caption = {.utf8 = caption},
        .description = {.utf8 = choice.presentation.description.utf8},
        .saved_name = choice.saved_name, .aliases = choice.aliases, .alias_count = choice.alias_count,
        .allowed = choice.availability.shown && choice.availability.allowed};
    return true;
}

static enum FM_ActionAdmission admission(struct FM_SettingRequest result)
{
    switch (result.admission) {
    case FM_SETTING_ACCEPTED: return FM_ACTION_ACCEPTED;
    case FM_SETTING_REFUSED: return FM_ACTION_REFUSED;
    default: return FM_ACTION_REJECTED;
    }
}

static enum FM_ActionCompletion completion(enum FM_SettingCompletion outcome)
{
    switch (outcome) {
    case FM_SETTING_COMMITTED: return FM_ACTION_COMMITTED;
    case FM_SETTING_SUPERSEDED: return FM_ACTION_SUPERSEDED;
    case FM_SETTING_PENDING: return FM_ACTION_PENDING;
    default: return FM_ACTION_FAILED;
    }
}

void FM_ActionsSyncStock(void)
{
    if (syncing)
        return;
    if (restoring && !request) {
        syncing = true;
        const struct FM_SettingRequest retry = FM_StockSettingsCancelPreview(settings, preview);
        syncing = false;
        if (retry.admission == FM_SETTING_REFUSED)
            return;
        if (retry.admission != FM_SETTING_ACCEPTED || !retry.token) {
            const FM_ActionSession owner = restoring;
            restoring = 0;
            (void)FM_ActionsRestored(owner, FM_ACTION_RESTORE_FAILED);
            return;
        }
        request = retry.token;
    }
    struct FM_SettingOutcome outcome;
    if (!request || !FM_StockSettingsOutcome(settings, request, &outcome) ||
        outcome.completion == FM_SETTING_PENDING)
        return;
    if (restoring) {
        const FM_ActionSession owner = restoring;
        request = 0;
        restoring = 0;
        (void)FM_ActionsRestored(owner, outcome.completion == FM_SETTING_COMMITTED ?
            FM_ACTION_RESTORED : FM_ACTION_RESTORE_FAILED);
        return;
    }
    if (detached && !cleaning && outcome.completion != FM_SETTING_COMMITTED) {
        /* A stock part may still own the failed picker. Drain its close
         * before handing control to another preview or native screen. */
        syncing = true;
        const struct FM_SettingRequest close = FM_StockSettingsCancelPreview(settings, preview);
        syncing = false;
        if (close.admission == FM_SETTING_REFUSED)
            return;
        detached_result = completion(outcome.completion);
        cleaning = true;
        if (close.admission == FM_SETTING_ACCEPTED && close.token) {
            request = close.token;
            if (!FM_StockSettingsOutcome(settings, request, &outcome) ||
                outcome.completion == FM_SETTING_PENDING)
                return;
        }
    }
    const enum FM_ActionCompletion result = cleaning ? detached_result : completion(outcome.completion);
    const FM_ActionToken token = applying;
    const struct FM_ActionExtender *extender = extending;
    request = 0;
    applying = 0;
    extending = NULL;
    detached = cleaning = false;
    if (extender && result == FM_ACTION_COMMITTED &&
        extender->apply(extender->context, extending_ref, extending_key, token) == FM_ACTION_ACCEPTED)
        return;
    (void)FM_ActionsComplete(token, extender && result == FM_ACTION_COMMITTED ? FM_ACTION_FAILED : result);
}

static enum FM_ActionAdmission track(struct FM_SettingRequest result, struct FM_ActionRef ref,
    struct FM_ActionRoute route, FM_ActionToken token, bool from_preview)
{
    if (result.admission != FM_SETTING_ACCEPTED)
        return admission(result);
    if (!result.token) {
        (void)FM_ActionsComplete(token, FM_ACTION_FAILED);
        return FM_ACTION_ACCEPTED;
    }
    applying = token;
    request = result.token;
    extending = route.extender;
    extending_ref = ref;
    extending_key = route.key;
    detached = from_preview;
    FM_ActionsSyncStock();
    return FM_ACTION_ACCEPTED;
}

enum FM_ActionAdmission FM_StockActions_apply(struct FM_ActionRef ref,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    if (request)
        return FM_ACTION_REFUSED;
    const struct FM_StockActionBinding *binding = binding_for(ref);
    if (!binding)
        return FM_ACTION_REJECTED;
    const struct FM_SettingSelection choice = {route.native_key, route.revision};
    return track(FM_StockSettingsApply(settings, binding->setting, choice), ref, route, token, false);
}

enum FM_ActionAdmission FM_StockActions_begin(struct FM_ActionRef ref, FM_ActionSession owner)
{
    (void)owner;
    if (request)
        return FM_ACTION_REFUSED;
    const struct FM_StockActionBinding *binding = binding_for(ref);
    return admission(FM_StockSettingsBeginPreview(settings, binding->setting, &preview));
}

static struct FM_SettingRequest preview_option(struct FM_ActionRef ref, struct FM_ActionRoute route, bool commit)
{
    if (!binding_for(ref))
        return (struct FM_SettingRequest){.admission = FM_SETTING_REJECTED};
    const struct FM_SettingSelection choice = {route.native_key, route.revision};
    return commit ? FM_StockSettingsCommitPreview(settings, preview, choice) :
        FM_StockSettingsPreview(settings, preview, choice);
}

enum FM_ActionAdmission FM_StockActions_preview(struct FM_ActionRef ref, FM_ActionSession owner,
    struct FM_ActionRoute route)
{
    const enum FM_ActionAdmission result = admission(preview_option(ref, route, false));
    if (result != FM_ACTION_ACCEPTED || !route.extender || !route.extender->preview)
        return result;
    return route.extender->preview(route.extender->context, ref, owner, route.key);
}

enum FM_ActionAdmission FM_StockActions_commit(struct FM_ActionRef ref, FM_ActionSession owner,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    (void)owner;
    return track(preview_option(ref, route, true), ref, route, token, true);
}

enum FM_ActionRestore FM_StockActions_cancel(struct FM_ActionRef ref, FM_ActionSession owner)
{
    (void)ref;
    const struct FM_SettingRequest result = FM_StockSettingsCancelPreview(settings, preview);
    if (result.admission == FM_SETTING_REFUSED) {
        restoring = owner;
        return FM_ACTION_RESTORING;
    }
    if (result.admission != FM_SETTING_ACCEPTED || !result.token)
        return FM_ACTION_RESTORE_FAILED;
    struct FM_SettingOutcome outcome;
    if (FM_StockSettingsOutcome(settings, result.token, &outcome) && outcome.completion != FM_SETTING_PENDING)
        return outcome.completion == FM_SETTING_COMMITTED ? FM_ACTION_RESTORED : FM_ACTION_RESTORE_FAILED;
    restoring = owner;
    request = result.token;
    return FM_ACTION_RESTORING;
}

enum FM_ActionAdmission FM_StockActions_hold(struct FM_ActionRef ref, enum FM_ActionHold phase)
{
    (void)ref;
    (void)phase;
    return FM_ACTION_REJECTED;
}

bool FM_StockActions_shown(struct FM_ActionRef ref, const struct FM_ActionChoice *choice)
{
    (void)ref;
    (void)choice;
    return true;
}

void FM_StockActions_save(struct FM_ActionRef ref)
{
    /* Stock settings persist the committed choice. */
    (void)ref;
}

static void changed(void *unused, struct FM_SettingRef ref)
{
    (void)unused;
    FM_ActionsSyncStock();
    if (!ref.setting) {
        FM_ActionsChanged((struct FM_ActionRef){0});
        return;
    }
    for (size_t i = 0; i < binding_count; ++i)
        if (bindings[i].setting.setting == ref.setting && bindings[i].setting.instance == ref.instance &&
            bindings[i].setting.target == ref.target && bindings[i].setting.session == ref.session)
            FM_ActionsChanged(action_ref(&bindings[i]));
}

/* A choice made in a stock menu clears the action's extensions. */
static void stock_chosen(void *unused, const struct FM_SettingChange *change)
{
    (void)unused;
    if (!(change->provenance & FM_SETTING_STOCK_USER))
        return;
    FM_ActionsSyncStock();
    for (size_t i = 0; i < binding_count; ++i)
        if (bindings[i].setting.setting == change->ref.setting && bindings[i].setting.instance == change->ref.instance &&
            bindings[i].setting.target == change->ref.target && bindings[i].setting.session == change->ref.session)
            FM_ActionsNativeChosen(action_ref(&bindings[i]));
}

bool FM_ActionsAttachStock(struct FM_StockSettings *service,
    const struct FM_StockActionBinding *entries, size_t count)
{
    static const struct FM_SettingObserver observer = {.changed = stock_chosen, .actions_changed = changed};
    if (settings || !service || !entries || !count)
        return false;
    for (size_t i = 1; i < count; ++i) {
        const struct FM_ActionRef previous = action_ref(&entries[i - 1]);
        const struct FM_ActionRef current = action_ref(&entries[i]);
        if (current.declaration < previous.declaration ||
            (current.declaration == previous.declaration && current.instance <= previous.instance))
            return false;
    }
    settings = service;
    bindings = entries;
    binding_count = count;
    if (!FM_ActionsRegisterRange(entries[0].declaration, entries[count - 1].declaration)) {
        settings = NULL;
        bindings = NULL;
        binding_count = 0;
        return false;
    }
    (void)FM_StockSettingsObserve(settings, &observer);
    return true;
}
