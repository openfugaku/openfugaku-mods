#include "stock_settings_host.h"

#include <string.h>

static const struct FM_SettingRef films = {FM_SETTING(FilmSimulation), FM_SETTING_LIVE, 0, 0};
static const char *const classic_aliases[] = {"legacy-classic"};

static const struct FM_SettingChoice numeric[] = {
    {.key = 1, .saved_name = "low", .value = {FM_SETTING_STEP_TENTHS, {.number = -10}}},
    {.key = 2, .saved_name = "high", .value = {FM_SETTING_STEP_TENTHS, {.number = 10}}},
};
static const struct FM_SettingChoice highlight_steps[] = {
    {.key = 1, .saved_name = "minus_half", .value = {FM_SETTING_STEP_TENTHS, {.number = -5}}},
    {.key = 2, .saved_name = "zero", .value = {FM_SETTING_STEP_TENTHS, {.number = 0}}},
    {.key = 3, .saved_name = "plus_half", .value = {FM_SETTING_STEP_TENTHS, {.number = 5}}},
};
static const struct FM_SettingChoice sizes[] = {
    {.key = 1, .saved_name = "large", .value = {FM_SETTING_NAME, {.name = "large"}}},
    {.key = 2, .saved_name = "small", .value = {FM_SETTING_NAME, {.name = "small"}}},
};
static const struct FM_SettingChoice aspects[] = {
    {.key = 1, .saved_name = "3:2", .value = {FM_SETTING_ASPECT_RATIO, {.fraction = {3, 2}}}},
    {.key = 2, .saved_name = "16:9", .value = {FM_SETTING_ASPECT_RATIO, {.fraction = {16, 9}}}},
};
static const struct FM_SettingChoice wb_modes[] = {
    {.key = 1, .saved_name = "auto", .value = {FM_SETTING_NAME, {.name = "auto"}}},
    {.key = 2, .saved_name = "kelvin", .value = {FM_SETTING_NAME, {.name = "kelvin"}}},
};
static const struct FM_SettingChoice wb_red[] = {
    {.key = 1, .saved_name = "-10", .value = {FM_SETTING_WB_RED_SHIFT, {.number = -10}}},
    {.key = 2, .saved_name = "+10", .value = {FM_SETTING_WB_RED_SHIFT, {.number = 10}}},
};
static const struct FM_SettingChoice wb_blue[] = {
    {.key = 1, .saved_name = "-10", .value = {FM_SETTING_WB_BLUE_SHIFT, {.number = -10}}},
    {.key = 2, .saved_name = "+10", .value = {FM_SETTING_WB_BLUE_SHIFT, {.number = 10}}},
};
static const struct FM_SettingChoice iso[] = {
    {.key = 2, .saved_name = "auto2", .value = {FM_SETTING_NAME, {.name = "auto2"}}},
    {.key = 3, .saved_name = "400", .value = {FM_SETTING_SENSITIVITY, {.number = 400}}},
};
static const struct FM_SettingChoice temperatures[] = {
    {.key = 1, .saved_name = "3000", .value = {FM_SETTING_KELVIN, {.number = 3000}}},
    {.key = 2, .saved_name = "5000", .value = {FM_SETTING_KELVIN, {.number = 5000}}},
};
static const struct FM_SettingChoice iso_limits[] = {
    {.key = 1, .saved_name = "200", .value = {FM_SETTING_SENSITIVITY, {.number = 200}}},
    {.key = 2, .saved_name = "400", .value = {FM_SETTING_SENSITIVITY, {.number = 400}}},
};
static const struct FM_SettingChoice shutter_times[] = {
    {.key = 1, .saved_name = "1/60", .value = {FM_SETTING_SHUTTER_SECONDS, {.fraction = {1, 60}}}},
    {.key = 2, .saved_name = "1/30", .value = {FM_SETTING_SHUTTER_SECONDS, {.fraction = {1, 30}}}},
    {.key = 3, .saved_name = "auto", .value = {FM_SETTING_NAME, {.name = "auto"}}},
    {.key = 4, .saved_name = "fraction-limit", .value = {FM_SETTING_SHUTTER_SECONDS,
        {.fraction = {UINT32_MAX, UINT32_MAX - 1u}}}},
};
static const unsigned int host_coverage =
    FM_SETTING_STOCK_USER | FM_SETTING_MOD_APPLY | FM_SETTING_BANK_RECALL |
    FM_SETTING_SHOOTING_RESET | FM_SETTING_BOOT_RESTORE | FM_SETTING_RECOVERY;

#define HOST_SETTING(name) FM_STOCK_SETTING_DEFINE(name, 0)
FM_STOCK_SETTINGS(HOST_SETTING)
#undef HOST_SETTING

static enum HostCell cell_for(const struct HostStockSettings *host, struct FM_SettingRef ref)
{
    if (ref.instance == FM_SETTING_ISO_AUTO_PROFILE && ref.target >= 1 && ref.target <= 3) {
        if (ref.setting->id == FM_Setting_IsoAutoBase) return (enum HostCell)(HOST_ISO_BASE1 + ref.target - 1);
        if (ref.setting->id == FM_Setting_IsoAutoMaximum) return (enum HostCell)(HOST_ISO_MAX1 + ref.target - 1);
        if (ref.setting->id == FM_Setting_IsoAutoMinimumShutter) return (enum HostCell)(HOST_ISO_SHUTTER1 + ref.target - 1);
    }
    if (ref.instance == FM_SETTING_FUNCTION_BUTTON && ref.setting->id == FM_Setting_FnAssignment &&
        ref.target >= 1 && ref.target <= 2)
        return ref.target == 1 ? HOST_FN1 : HOST_FN2;
    if (ref.instance == FM_SETTING_BRACKET_BANK && ref.setting->id == FM_Setting_FilmSimulation &&
        ref.target >= 1 && ref.target <= 6)
        return (enum HostCell)(HOST_BRACKET_FIRST + ref.target - 1);
    if (ref.instance == FM_SETTING_BANK_EDIT && ref.setting->id == FM_Setting_FilmSimulation &&
        ref.target == 1 && ref.session == host->bank_session)
        return HOST_BANK;
    if (ref.instance != FM_SETTING_LIVE)
        return HOST_CELL_COUNT;
    switch (ref.setting->id) {
    case FM_Setting_FilmSimulation:
        return HOST_LIVE;
    case FM_Setting_Iso:
        return HOST_ISO;
    case FM_Setting_HighlightTone:
        return HOST_HIGHLIGHT;
    case FM_Setting_ImageSize:
        return HOST_SIZE;
    case FM_Setting_AspectRatio:
        return HOST_ASPECT;
    case FM_Setting_WhiteBalance:
        return HOST_WB;
    case FM_Setting_WhiteBalanceTemperature:
        return HOST_WB_KELVIN;
    case FM_Setting_WhiteBalanceRed:
        return HOST_WB_RED;
    case FM_Setting_WhiteBalanceBlue:
        return HOST_WB_BLUE;
    default:
        return HOST_CELL_COUNT;
    }
}

static struct FM_SettingDescription describe(const void *context, enum FM_SettingId id)
{
    const struct HostStockSettings *host = context;
    struct FM_SettingDescription description = {0};
    if (!host->catalog)
        return description;
    for (size_t operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        description.support[operation] = id == FM_Setting_Heif ? FM_SETTING_ABSENT : FM_SETTING_UNSUPPORTED;
    switch (id) {
    case FM_Setting_FilmSimulation:
    case FM_Setting_Iso:
    case FM_Setting_IsoAutoBase:
    case FM_Setting_IsoAutoMaximum:
    case FM_Setting_IsoAutoMinimumShutter:
    case FM_Setting_FnAssignment:
    case FM_Setting_HighlightTone:
    case FM_Setting_ImageSize:
    case FM_Setting_AspectRatio:
    case FM_Setting_WhiteBalance:
    case FM_Setting_WhiteBalanceTemperature:
    case FM_Setting_WhiteBalanceRed:
    case FM_Setting_WhiteBalanceBlue:
        description.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_REPORT_CHANGES] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_HOLD] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_LIFT] = host->can_lift ? FM_SETTING_SUPPORTED : FM_SETTING_UNSUPPORTED;
        if (host->can_lift)
            description.lift_rules = FM_SETTING_STOCK_RULE_BIT(FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY);
        description.selected_read = true;
        description.effective_read = id == FM_Setting_Iso;
        description.value_forms = id == FM_Setting_AspectRatio
            ? FM_SETTING_VALUE_FORM(FM_SETTING_ASPECT_RATIO)
            : (id == FM_Setting_WhiteBalance || id == FM_Setting_ImageSize)
            ? FM_SETTING_VALUE_FORM(FM_SETTING_NAME)
            : id == FM_Setting_WhiteBalanceRed ? FM_SETTING_VALUE_FORM(FM_SETTING_WB_RED_SHIFT)
            : id == FM_Setting_WhiteBalanceBlue ? FM_SETTING_VALUE_FORM(FM_SETTING_WB_BLUE_SHIFT)
            : id == FM_Setting_WhiteBalanceTemperature ? FM_SETTING_VALUE_FORM(FM_SETTING_KELVIN)
            : id == FM_Setting_IsoAutoMinimumShutter
            ? FM_SETTING_VALUE_FORM(FM_SETTING_NAME) | FM_SETTING_VALUE_FORM(FM_SETTING_SHUTTER_SECONDS)
            : (id == FM_Setting_IsoAutoBase || id == FM_Setting_IsoAutoMaximum)
            ? FM_SETTING_VALUE_FORM(FM_SETTING_SENSITIVITY)
            : id == FM_Setting_Iso
            ? FM_SETTING_VALUE_FORM(FM_SETTING_NAME) | FM_SETTING_VALUE_FORM(FM_SETTING_SENSITIVITY)
            : FM_SETTING_VALUE_FORM(FM_SETTING_STEP_TENTHS);
        description.change_coverage = host_coverage;
        description.witness = FM_SETTING_WITNESS_STORED | FM_SETTING_WITNESS_SHOOTING;
        break;
    default:
        return description;
    }
    if (id == FM_Setting_FilmSimulation) {
        description.value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_FILM_NAME);
        description.preview_qualified = true;
        description.support[FM_SETTING_PREVIEW] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_EXTEND] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_HIDE_CHOICES] = FM_SETTING_SUPPORTED;
        description.support[FM_SETTING_RELABEL_CHOICES] = FM_SETTING_SUPPORTED;
        description.witness |= FM_SETTING_WITNESS_PROCESSING;
        description.startup_read = description.published_read = true;
    }
    if (host->ordered)
        description.ordered_forms = description.value_forms &
            ~(FM_SETTING_VALUE_FORM(FM_SETTING_NAME) | FM_SETTING_VALUE_FORM(FM_SETTING_FILM_NAME) |
              FM_SETTING_VALUE_FORM(FM_SETTING_ASPECT_RATIO));
    if (id == FM_Setting_WhiteBalance || id == FM_Setting_WhiteBalanceTemperature ||
        id == FM_Setting_ImageSize || id == FM_Setting_AspectRatio)
        description.witness |= FM_SETTING_WITNESS_DEPENDENTS;
    return description;
}

static struct FM_SettingDescription describe_ref(const void *context, struct FM_SettingRef ref)
{
    if ((ref.setting->id == FM_Setting_FnAssignment && ref.instance == FM_SETTING_FUNCTION_BUTTON) ||
        (ref.setting->id == FM_Setting_FilmSimulation && (ref.instance == FM_SETTING_LIVE ||
            ref.instance == FM_SETTING_BRACKET_BANK || ref.instance == FM_SETTING_BANK_EDIT)) ||
        ((ref.setting->id == FM_Setting_IsoAutoBase || ref.setting->id == FM_Setting_IsoAutoMaximum ||
            ref.setting->id == FM_Setting_IsoAutoMinimumShutter) && ref.instance == FM_SETTING_ISO_AUTO_PROFILE) ||
        (ref.instance == FM_SETTING_LIVE && ref.setting->id != FM_Setting_FnAssignment))
    {
        struct FM_SettingDescription result = describe(context, ref.setting->id);
        if (ref.instance != FM_SETTING_LIVE) {
            result.preview_qualified = false;
            result.support[FM_SETTING_PREVIEW] = FM_SETTING_UNSUPPORTED;
            result.support[FM_SETTING_EXTEND] = FM_SETTING_UNSUPPORTED;
            result.support[FM_SETTING_HIDE_CHOICES] = FM_SETTING_UNSUPPORTED;
            result.support[FM_SETTING_RELABEL_CHOICES] = FM_SETTING_UNSUPPORTED;
        }
        return result;
    }
    struct FM_SettingDescription result = {0};
    for (size_t op = 0; op < FM_SETTING_OPERATION_COUNT; ++op)
        result.support[op] = FM_SETTING_UNSUPPORTED;
    return result;
}

static const struct FM_SettingChoice *choices(const struct HostStockSettings *host, enum FM_SettingId id, size_t *count)
{
    if (id == FM_Setting_FilmSimulation) {
        *count = host->film_count;
        return host->films;
    }
    *count = id == FM_Setting_IsoAutoMinimumShutter ? 4 : id == FM_Setting_HighlightTone ? 3 : 2;
    if (id == FM_Setting_ImageSize) return sizes;
    if (id == FM_Setting_AspectRatio) return aspects;
    if (id == FM_Setting_HighlightTone) return highlight_steps;
    if (id == FM_Setting_WhiteBalance) return wb_modes;
    if (id == FM_Setting_WhiteBalanceRed) return wb_red;
    if (id == FM_Setting_WhiteBalanceBlue) return wb_blue;
    if (id == FM_Setting_WhiteBalanceTemperature) return temperatures;
    if (id == FM_Setting_IsoAutoMinimumShutter) return shutter_times;
    if (id == FM_Setting_IsoAutoBase || id == FM_Setting_IsoAutoMaximum) return iso_limits;
    return id == FM_Setting_Iso ? iso : numeric;
}

static struct FM_SettingAvailability availability(const struct HostStockSettings *host,
    struct FM_SettingRef ref, const struct FM_SettingChoice *choice)
{
    bool lifted = false;
    bool raw_block = choice && choice->added && (choice->key == 9 || choice->key == 11);
    bool other_block = choice && choice->added && (choice->key == 10 || choice->key == 11);
    struct FM_SettingAvailability available = {
        .requested_shown = choice ? choice->availability.requested_shown : true,
        .shown = choice ? choice->availability.shown : true,
        .allowed = !raw_block && !other_block,
    };
    for (size_t i = 0; i < sizeof host->rules / sizeof *host->rules; ++i) {
        const struct HostSettingRule *rule = &host->rules[i];
        if (!rule->owner || !FM_StockSettingsSameRef(rule->ref, ref) ||
            (rule->choice_only && (!choice || !choice->saved_name || strcmp(rule->choice_name, choice->saved_name))))
            continue;
        if (rule->rule == FM_SETTING_HOLD_DISALLOWED) {
            available.allowed = false;
            available.reason = rule->reason;
            available.reason_artwork = rule->artwork;
            return available;
        }
        if (rule->rule == FM_SETTING_LIFT_STOCK_RULE &&
            rule->stock_rule == FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY)
            lifted = true;
    }
    available.allowed = (!raw_block || lifted) && !other_block;
    return available;
}

static FM_SettingRevision revision_for(const struct HostStockSettings *host, enum FM_SettingId id)
{
    if (id == FM_Setting_FilmSimulation) return host->revision;
    if (id == FM_Setting_ImageSize) return host->shape_revision[0];
    if (id == FM_Setting_AspectRatio) return host->shape_revision[1];
    return 1;
}

static enum FM_SettingReadResult read(const void *context, struct FM_SettingRef ref,
    enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{
    const struct HostStockSettings *host = context;
    enum HostCell cell = cell_for(host, ref);
    if (cell == HOST_CELL_COUNT)
        return FM_SETTING_READ_INVALID;
    if ((mode == FM_SETTING_UI_READ && host->execution != HOST_UI) ||
        (mode == FM_SETTING_STARTUP_READ && host->execution != HOST_STARTUP))
        return FM_SETTING_READ_DENIED;
    const struct HostValue *value = &host->value[cell];
    size_t count;
    choices(host, ref.setting->id, &count);
    *out = (struct FM_SettingRead){
        .revision = revision_for(host, ref.setting->id),
        .choice_count = count,
        .has_selected = value->selected_present,
        .selected = mode == FM_SETTING_PUBLISHED_READ ? value->published : value->selected,
        .has_effective = ref.setting->id == FM_Setting_Iso,
        .effective = {FM_SETTING_SENSITIVITY, {.number = 640}},
        .availability = availability(host, ref, NULL),
        .unresolved = (host->unresolved & (1u << cell)) != 0,
    };
    return FM_SETTING_READ_OK;
}

static enum FM_SettingReadResult choice(const void *context, struct FM_SettingRef ref,
    FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out)
{
    const struct HostStockSettings *host = context;
    size_t count;
    const struct FM_SettingChoice *list = choices(host, ref.setting->id, &count);
    if (cell_for(host, ref) == HOST_CELL_COUNT || index >= count)
        return FM_SETTING_READ_INVALID;
    if (revision != revision_for(host, ref.setting->id))
        return FM_SETTING_READ_STALE;
    *out = list[index];
    out->availability = availability(host, ref, &list[index]);
    if (ref.setting->id != FM_Setting_FilmSimulation)
        out->availability.requested_shown = out->availability.shown = true;
    return FM_SETTING_READ_OK;
}

static void actions_changed(struct HostStockSettings *host, struct FM_SettingRef ref)
{
    if (host->observer.actions_changed)
        host->observer.actions_changed(host->observer.context, ref);
}

static void changed(struct HostStockSettings *host, struct FM_SettingRef ref, uint32_t key,
    enum FM_SettingProvenance provenance, uint64_t recall_identity)
{
    size_t count;
    const struct FM_SettingChoice *list = choices(host, ref.setting->id, &count);
    if (!host->observer.changed || !(host_coverage & provenance))
        return;
    for (size_t i = 0; i < count; ++i) {
        if (list[i].key != key)
            continue;
        struct FM_SettingChange change = {ref, list[i].value, provenance, recall_identity};
        host->observer.changed(host->observer.context, &change);
        return;
    }
}

static struct FM_SettingRequest result(enum FM_SettingAdmission admission, enum FM_SettingReason reason)
{
    return (struct FM_SettingRequest){admission, reason, 0};
}

static struct FM_SettingRequest token(struct HostStockSettings *host, enum FM_SettingCompletion completion,
    enum FM_SettingFailureState failure)
{
    FM_SettingToken id = ++host->last;
    host->outcomes[id % 32] = (struct FM_SettingOutcome){completion, failure, FM_SETTING_SAVE_NONE};
    return (struct FM_SettingRequest){FM_SETTING_ACCEPTED, FM_SETTING_REASON_NONE, id};
}

static bool outcome(const void *context, FM_SettingToken id, struct FM_SettingOutcome *out)
{
    const struct HostStockSettings *host = context;
    if (!id || id > host->last || host->last - id >= 32)
        return false;
    *out = host->outcomes[id % 32];
    return true;
}

static bool shape_cell(enum HostCell cell)
{
    return cell == HOST_SIZE || cell == HOST_ASPECT;
}

static enum HostCell shape_peer(enum HostCell cell)
{
    return cell == HOST_SIZE ? HOST_ASPECT : HOST_SIZE;
}

static bool shape_allowed(enum HostCell cell, uint32_t key, uint32_t peer)
{
    uint32_t size = cell == HOST_SIZE ? key : peer;
    uint32_t aspect = cell == HOST_ASPECT ? key : peer;
    return size != 2 || aspect != 2;
}

static struct FM_SettingRequest schedule(struct HostStockSettings *host, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, enum HostWorkKind kind)
{
    if (host->work.token || host->pending_save)
        return result(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (host->blocked)
        return result(FM_SETTING_REFUSED, FM_SETTING_PUBLICATION_BLOCKED);
    enum HostCell cell = cell_for(host, ref);
    enum HostCell peer = shape_cell(cell) ? shape_peer(cell) : HOST_CELL_COUNT;
    if (peer != HOST_CELL_COUNT && (host->unresolved & (1u << peer)))
        return result(FM_SETTING_REFUSED, FM_SETTING_GROUP_UNRESOLVED);
    if (peer != HOST_CELL_COUNT && !shape_allowed(cell, selection.key, host->value[peer].selected))
        return result(FM_SETTING_REJECTED, FM_SETTING_DISALLOWED);
    struct FM_SettingRequest request = token(host, FM_SETTING_PENDING, FM_SETTING_UNCHANGED);
    host->work = (struct HostWork){.ref = ref, .choice = selection, .before = host->value[cell],
        .before_red = host->value[HOST_WB_RED], .before_blue = host->value[HOST_WB_BLUE],
        .peer_cell = peer, .kind = kind, .cell = cell, .token = request.token};
    if (peer != HOST_CELL_COUNT) {
        host->work.before_peer = host->value[peer];
        host->work.peer_revision = host->shape_revision[peer == HOST_ASPECT];
    }
    return request;
}

static struct FM_SettingRequest apply(void *context, struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    struct HostStockSettings *host = context;
    if (host->preview && FM_StockSettingsSameRef(ref, host->preview_ref))
        return result(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    return schedule(host, ref, selection, HOST_APPLY);
}

static struct FM_SettingRequest begin_preview(void *context, struct FM_SettingRef ref, FM_SettingPreview *session)
{
    struct HostStockSettings *host = context;
    enum HostCell cell = cell_for(host, ref);
    if (host->execution != HOST_UI || cell == HOST_CELL_COUNT || ref.instance != FM_SETTING_LIVE)
        return result(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (host->preview || host->work.token || host->pending_save)
        return result(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (host->unresolved & (1u << cell))
        return result(FM_SETTING_REFUSED, FM_SETTING_GROUP_UNRESOLVED);
    host->preview_ref = ref;
    host->preview_opening = host->value[cell];
    *session = host->preview = ++host->next_preview;
    return token(host, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED);
}

static struct FM_SettingRequest preview(void *context, FM_SettingPreview session,
    struct FM_SettingSelection selection, bool commit)
{
    struct HostStockSettings *host = context;
    struct FM_SettingChoice selected;
    if (!session || session != host->preview)
        return result(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    enum FM_SettingReason reason = FM_StockSettingsCheckSelection(&host->service, host->preview_ref, selection, &selected);
    if (reason)
        return result(reason == FM_SETTING_GROUP_UNRESOLVED ? FM_SETTING_REFUSED : FM_SETTING_REJECTED, reason);
    return schedule(host, host->preview_ref, selection, commit ? HOST_PREVIEW_COMMIT : HOST_PREVIEW);
}

static struct FM_SettingRequest cancel_preview(void *context, FM_SettingPreview session)
{
    struct HostStockSettings *host = context;
    if (!session || session != host->preview)
        return result(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    if (host->work.token && host->work.handed_to_stock)
        return result(FM_SETTING_REFUSED, FM_SETTING_BUSY);
    if (host->work.token) {
        host->outcomes[host->work.token % 32].completion = FM_SETTING_SUPERSEDED;
        host->work.token = 0;
    }
    enum HostCell cell = cell_for(host, host->preview_ref);
    host->preview = 0;
    if (host->value[cell].owner != host->preview_opening.owner)
        return token(host, FM_SETTING_FAILED, FM_SETTING_UNCHANGED);
    host->value[cell] = host->preview_opening;
    return token(host, FM_SETTING_COMMITTED, FM_SETTING_RESTORED);
}

static enum FM_SettingReason rule(void *context, struct FM_SettingRef ref, const struct FM_SettingRuleRequest *req)
{
    struct HostStockSettings *host = context;
    if (host->execution != HOST_UI || cell_for(host, ref) == HOST_CELL_COUNT)
        return FM_SETTING_INVALID_REFERENCE;
    if (req->rule == FM_SETTING_LIFT_STOCK_RULE && !host->can_lift)
        return FM_SETTING_OPERATION_UNSUPPORTED;
    if (req->rule == FM_SETTING_LIFT_STOCK_RULE &&
        req->stock_rule != FM_SETTING_STOCK_RULE_RAW_COMPATIBILITY)
        return FM_SETTING_OPERATION_UNSUPPORTED;
    if (req->rule == FM_SETTING_HIDE) {
        if (!req->choice_only || ref.setting->id != FM_Setting_FilmSimulation || req->selection.revision != host->revision)
            return FM_SETTING_STALE_REVISION;
        struct FM_SettingChoice *choice = NULL;
        for (size_t i = 0; i < host->film_count; ++i)
            if (host->films[i].key == req->selection.key) choice = &host->films[i];
        if (!choice || !choice->saved_name || strlen(choice->saved_name) >= sizeof host->rules[0].choice_name)
            return FM_SETTING_INVALID_CHOICE;
        struct HostSettingRule *existing = NULL, *empty = NULL;
        for (size_t i = 0; i < sizeof host->rules / sizeof *host->rules; ++i) {
            struct HostSettingRule *entry = &host->rules[i];
            if (!entry->owner && !empty) empty = entry;
            if (entry->owner == req->owner && entry->rule == FM_SETTING_HIDE &&
                FM_StockSettingsSameRef(entry->ref, ref) && !strcmp(entry->choice_name, choice->saved_name))
                existing = entry;
        }
        if (req->active && !existing && !empty) return FM_SETTING_BUSY;
        if (req->active) {
            struct HostSettingRule *slot = existing ? existing : empty;
            *slot = (struct HostSettingRule){.rule = FM_SETTING_HIDE, .ref = ref,
                .owner = req->owner, .key = req->selection.key, .choice_only = true};
            strcpy(slot->choice_name, choice->saved_name);
        } else if (existing) {
            existing->owner = 0;
        }
        bool hidden = false;
        for (size_t i = 0; i < sizeof host->rules / sizeof *host->rules; ++i) {
            const struct HostSettingRule *entry = &host->rules[i];
            if (entry->owner && entry->rule == FM_SETTING_HIDE &&
                FM_StockSettingsSameRef(entry->ref, ref) && !strcmp(entry->choice_name, choice->saved_name))
                hidden = true;
        }
        choice->availability.requested_shown = !hidden;
        HostStockSettingsPicker(host, host->picker_open);
        return FM_SETTING_REASON_NONE;
    }
    const char *identity = NULL;
    if (req->choice_only) {
        FM_SettingRevision revision = revision_for(host, ref.setting->id);
        if (req->selection.revision != revision) return FM_SETTING_STALE_REVISION;
        size_t count;
        const struct FM_SettingChoice *list = choices(host, ref.setting->id, &count);
        for (size_t i = 0; i < count; ++i)
            if (list[i].key == req->selection.key) identity = list[i].saved_name;
        if (!identity || strlen(identity) >= sizeof host->rules[0].choice_name) return FM_SETTING_INVALID_CHOICE;
    }
    struct HostSettingRule *slot = NULL;
    for (size_t i = 0; i < sizeof host->rules / sizeof *host->rules; ++i) {
        struct HostSettingRule *existing = &host->rules[i];
        if (existing->owner == req->owner && FM_StockSettingsSameRef(existing->ref, ref) && existing->rule == req->rule &&
            existing->choice_only == req->choice_only &&
            (req->rule != FM_SETTING_LIFT_STOCK_RULE || existing->stock_rule == req->stock_rule) &&
            (!identity || !strcmp(existing->choice_name, identity))) {
            slot = existing;
            break;
        }
        if (!existing->owner && !slot) slot = existing;
    }
    if (!slot) return FM_SETTING_BUSY;
    *slot = (struct HostSettingRule){.rule = req->rule, .stock_rule = req->stock_rule,
        .ref = ref, .owner = req->active ? req->owner : 0,
        .key = req->selection.key, .choice_only = req->choice_only, .reason = req->reason, .artwork = req->artwork};
    if (identity) strcpy(slot->choice_name, identity);
    actions_changed(host, ref);
    return FM_SETTING_REASON_NONE;
}

static enum FM_SettingReason relabel(void *context, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{
    struct HostStockSettings *host = context;
    if (host->execution != HOST_UI || ref.setting->id != FM_Setting_FilmSimulation || selection.revision != host->revision)
        return FM_SETTING_STALE_REVISION;
    for (size_t i = 0; i < host->film_count; ++i) {
        if (host->films[i].key == selection.key) {
            host->films[i].presentation = *presentation;
            actions_changed(host, ref);
            return FM_SETTING_REASON_NONE;
        }
    }
    return FM_SETTING_INVALID_CHOICE;
}

static bool clashes(const struct FM_SettingChoice *a, const struct FM_SettingChoice *b)
{
    if (!strcmp(a->saved_name, b->saved_name))
        return true;
    for (size_t i = 0; i < a->alias_count; ++i) {
        if (!strcmp(a->aliases[i], b->saved_name))
            return true;
        for (size_t j = 0; j < b->alias_count; ++j)
            if (!strcmp(a->aliases[i], b->aliases[j]))
                return true;
    }
    for (size_t i = 0; i < b->alias_count; ++i)
        if (!strcmp(a->saved_name, b->aliases[i]))
            return true;
    return false;
}

static enum FM_SettingReason enroll(void *context, struct FM_SettingRef ref, FM_SettingOwner owner,
    const struct FM_SettingChoice *added)
{
    struct HostStockSettings *host = context;
    (void)owner;
    if (host->execution != HOST_STARTUP || !FM_StockSettingsSameRef(ref, films) ||
        !added->added || !added->saved_name || !added->extension.stand_in ||
        host->film_count >= sizeof host->films / sizeof *host->films)
        return FM_SETTING_OPERATION_UNSUPPORTED;
    for (size_t i = 0; i < host->film_count; ++i)
        if (host->films[i].key == added->key || clashes(&host->films[i], added))
            return FM_SETTING_INVALID_CHOICE;
    host->films[host->film_count++] = *added;
    ++host->revision;
    return FM_SETTING_REASON_NONE;
}

static bool observe(void *context, const struct FM_SettingObserver *observer)
{
    struct HostStockSettings *host = context;
    host->observer = *observer;
    return true;
}

#define HOST(settings) ((struct HostStockSettings *)(void *)(settings))
struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{ return describe(HOST(settings), setting->id); }
struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{ return describe_ref(HOST(settings), ref); }
enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, enum FM_SettingReadContext mode, struct FM_SettingRead *out)
{ return read(HOST(settings), ref, mode, out); }
enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out,
    bool availability)
{ (void)availability; return choice(HOST(settings), ref, revision, index, out); }
struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection)
{ return apply(HOST(settings), ref, selection); }
struct FM_SettingRequest FM_StockSettings_providerRestorePreference(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    (void)settings; (void)ref; (void)selection;
    return (struct FM_SettingRequest){FM_SETTING_REJECTED, FM_SETTING_OPERATION_UNSUPPORTED, 0};
}
bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *settings, FM_SettingToken token,
    struct FM_SettingOutcome *out)
{ return outcome(HOST(settings), token, out); }
struct FM_SettingRequest FM_StockSettings_providerBeginPreview(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingPreview *session)
{ return begin_preview(HOST(settings), ref, session); }
struct FM_SettingRequest FM_StockSettings_providerPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session, struct FM_SettingSelection selection, bool commit)
{ return preview(HOST(settings), session, selection, commit); }
struct FM_SettingRequest FM_StockSettings_providerCancelPreview(struct FM_StockSettings *settings,
    FM_SettingPreview session)
{ return cancel_preview(HOST(settings), session); }
enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    const struct FM_SettingRuleRequest *request)
{ return rule(HOST(settings), ref, request); }
enum FM_SettingReason FM_StockSettings_providerRelabel(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    struct FM_SettingSelection selection, const struct FM_SettingPresentation *presentation)
{ return relabel(HOST(settings), ref, selection, presentation); }
enum FM_SettingReason FM_StockSettings_providerEnroll(struct FM_StockSettings *settings, struct FM_SettingRef ref,
    FM_SettingOwner owner, const struct FM_SettingChoice *choice)
{ return enroll(HOST(settings), ref, owner, choice); }
bool FM_StockSettings_providerObserve(struct FM_StockSettings *settings, const struct FM_SettingObserver *observer)
{ return observe(HOST(settings), observer); }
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

void HostStockSettingsInit(struct HostStockSettings *host)
{
    memset(host, 0, sizeof *host);
    host->catalog = true;
    host->ordered = true;
    host->bank_session = host->revision = host->selector = 1;
    host->shape_revision[0] = host->shape_revision[1] = 1;
    host->film_count = 2;
    host->films[0] = (struct FM_SettingChoice){
        .key = 1, .saved_name = "provia", .value = {FM_SETTING_FILM_NAME, {.film = "provia"}},
        .availability = {.requested_shown = true, .shown = true},
    };
    host->films[1] = (struct FM_SettingChoice){
        .key = 2, .saved_name = "classic", .aliases = classic_aliases, .alias_count = 1,
        .value = {FM_SETTING_FILM_NAME, {.film = "classic"}},
        .availability = {.requested_shown = true, .shown = true},
    };
    for (size_t i = 0; i < HOST_CELL_COUNT; ++i)
        host->value[i] = (struct HostValue){1, 1, 1, 1, 1, true, 0};
    host->value[HOST_ISO] = (struct HostValue){2, 2, 2, 2, 2, true, 0};
}

void HostStockSettingsPicker(struct HostStockSettings *host, bool open)
{
    bool publish = false;
    if (open && !host->picker_open)
        host->picker_revision = host->revision;
    host->picker_open = open;
    if (open)
        return;
    for (size_t i = 0; i < host->film_count; ++i) {
        struct FM_SettingChoice *entry = &host->films[i];
        bool shown = entry->availability.requested_shown || host->value[HOST_LIVE].selected == entry->key;
        if (entry->availability.shown != shown) {
            entry->availability.shown = shown;
            publish = true;
        }
    }
    if (publish) {
        ++host->revision;
        actions_changed(host, films);
    }
}

struct FM_SettingRequest HostStockSettingsNativePickerApply(struct HostStockSettings *host, uint32_t key)
{
    if (!host->picker_open)
        return result(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE);
    return FM_StockSettingsApply(&host->service, films, (struct FM_SettingSelection){key, host->picker_revision});
}

void HostStockSettingsReplaceFilm(struct HostStockSettings *host, struct FM_SettingChoice replacement)
{
    bool hidden = false;
    for (size_t i = 0; i < sizeof host->rules / sizeof *host->rules; ++i) {
        const struct HostSettingRule *entry = &host->rules[i];
        if (entry->owner && entry->rule == FM_SETTING_HIDE && FM_StockSettingsSameRef(entry->ref, films) &&
            replacement.saved_name && !strcmp(entry->choice_name, replacement.saved_name))
            hidden = true;
    }
    replacement.availability.requested_shown = replacement.availability.shown = !hidden;
    host->films[1] = replacement;
    ++host->revision;
    actions_changed(host, films);
}

static void finish(struct HostStockSettings *host, enum FM_SettingCompletion completion,
    enum FM_SettingFailureState failure, enum FM_SettingSave save)
{
    host->outcomes[host->work.token % 32] = (struct FM_SettingOutcome){completion, failure, save};
    host->work.token = 0;
}

bool HostStockSettingsDispatch(struct HostStockSettings *host)
{
    struct HostWork *work = &host->work;
    struct FM_SettingChoice selected;
    if (!work->token || work->handed_to_stock)
        return false;
    if (host->blocked || FM_StockSettingsCheckSelection(&host->service, work->ref, work->choice, &selected)) {
        finish(host, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
        return false;
    }
    if (work->peer_cell != HOST_CELL_COUNT &&
        ((host->unresolved & (1u << work->peer_cell)) ||
         host->shape_revision[work->peer_cell == HOST_ASPECT] != work->peer_revision ||
         host->value[work->peer_cell].selected != work->before_peer.selected ||
         !shape_allowed(work->cell, selected.key, host->value[work->peer_cell].selected))) {
        finish(host, FM_SETTING_FAILED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
        return false;
    }
    work->handed_to_stock = true;
    host->value[work->cell].working = host->value[work->cell].processing = selected.key;
    if (work->cell == HOST_WB_KELVIN) {
        host->value[HOST_WB_RED].working = host->value[HOST_WB_RED].processing = 1;
        host->value[HOST_WB_BLUE].working = host->value[HOST_WB_BLUE].processing = 1;
    }
    return true;
}

void HostStockSettingsComplete(struct HostStockSettings *host, enum HostPublication publication)
{
    struct HostWork *work = &host->work;
    if (!work->token || !work->handed_to_stock)
        return;
    struct HostValue *value = &host->value[work->cell];
    if (publication == HOST_RESTORE_PENDING) return;
    if (work->peer_cell != HOST_CELL_COUNT &&
        (value->owner != work->before.owner || host->value[work->peer_cell].owner != work->before_peer.owner)) {
        if (value->owner == work->before.owner) host->unresolved |= 1u << work->cell;
        if (host->value[work->peer_cell].owner == work->before_peer.owner) host->unresolved |= 1u << work->peer_cell;
        bool unresolved = value->owner == work->before.owner ||
            host->value[work->peer_cell].owner == work->before_peer.owner;
        finish(host, unresolved ? FM_SETTING_FAILED : FM_SETTING_SUPERSEDED,
            unresolved ? FM_SETTING_UNRESOLVED : FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
        return;
    }
    if (work->peer_cell != HOST_CELL_COUNT &&
        host->shape_revision[work->peer_cell == HOST_ASPECT] != work->peer_revision) {
        host->unresolved |= (1u << work->cell) | (1u << work->peer_cell);
        finish(host, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
        return;
    }
    if (work->cell == HOST_WB_KELVIN) {
        bool kelvin_taken = value->owner != work->before.owner;
        bool red_taken = host->value[HOST_WB_RED].owner != work->before_red.owner;
        bool blue_taken = host->value[HOST_WB_BLUE].owner != work->before_blue.owner;
        if (kelvin_taken || red_taken || blue_taken) {
            if (!kelvin_taken) host->unresolved |= 1u << HOST_WB_KELVIN;
            if (!red_taken) host->unresolved |= 1u << HOST_WB_RED;
            if (!blue_taken) host->unresolved |= 1u << HOST_WB_BLUE;
            bool unresolved = !kelvin_taken || !red_taken || !blue_taken;
            finish(host, unresolved ? FM_SETTING_FAILED : FM_SETTING_SUPERSEDED,
                unresolved ? FM_SETTING_UNRESOLVED : FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
            return;
        }
    } else if (value->owner != work->before.owner) {
        value->processing = value->working = value->selected;
        finish(host, FM_SETTING_SUPERSEDED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
        return;
    }
    bool valid = cell_for(host, work->ref) != HOST_CELL_COUNT;
    if (!valid || publication != HOST_WITNESSED) {
        if (valid && publication == HOST_RESTORED) {
            *value = work->before;
            if (work->peer_cell != HOST_CELL_COUNT) host->value[work->peer_cell] = work->before_peer;
            if (work->cell == HOST_WB_KELVIN) {
                host->value[HOST_WB_RED] = work->before_red;
                host->value[HOST_WB_BLUE] = work->before_blue;
            }
            finish(host, FM_SETTING_FAILED, FM_SETTING_RESTORED, FM_SETTING_SAVE_NONE);
        } else {
            host->unresolved |= (work->cell == HOST_WB || work->cell == HOST_WB_KELVIN)
                ? (1u << work->cell) | (1u << HOST_WB_RED) | (1u << HOST_WB_BLUE) : 1u << work->cell;
            if (work->peer_cell != HOST_CELL_COUNT) host->unresolved |= 1u << work->peer_cell;
            finish(host, FM_SETTING_FAILED, FM_SETTING_UNRESOLVED, FM_SETTING_SAVE_NONE);
        }
        return;
    }
    if (work->kind == HOST_PREVIEW) {
        finish(host, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, FM_SETTING_SAVE_NONE);
        return;
    }
    if (work->kind == HOST_PREVIEW_COMMIT)
        host->preview = 0;
    value->selected_present = true;
    value->selected = value->published = value->working;
    if (work->cell == HOST_WB_KELVIN) {
        host->value[HOST_WB_RED].selected = host->value[HOST_WB_RED].published = host->value[HOST_WB_RED].working;
        host->value[HOST_WB_BLUE].selected = host->value[HOST_WB_BLUE].published = host->value[HOST_WB_BLUE].working;
    }
    bool save = work->ref.instance != FM_SETTING_BANK_EDIT;
    enum FM_SettingSave save_result = FM_SETTING_SAVE_NONE;
    if (save && host->defer_save) {
        host->pending_save = work->token;
        host->save_cell = work->cell;
        host->save_snapshot = value->selected;
        host->save_wb_group = work->cell == HOST_WB_KELVIN;
        host->save_shape_group = work->peer_cell != HOST_CELL_COUNT;
        if (host->save_shape_group) {
            host->save_peer_cell = work->peer_cell;
            host->save_peer = host->value[work->peer_cell].selected;
        }
        host->save_red = host->value[HOST_WB_RED].selected;
        host->save_blue = host->value[HOST_WB_BLUE].selected;
        save_result = FM_SETTING_SAVE_PENDING;
    } else if (save) {
        value->persisted = value->selected;
        if (work->peer_cell != HOST_CELL_COUNT)
            host->value[work->peer_cell].persisted = host->value[work->peer_cell].selected;
        if (work->cell == HOST_WB_KELVIN) {
            host->value[HOST_WB_RED].persisted = host->value[HOST_WB_RED].selected;
            host->value[HOST_WB_BLUE].persisted = host->value[HOST_WB_BLUE].selected;
        }
        save_result = FM_SETTING_SAVE_COMMITTED;
    }
    struct FM_SettingRef ref = work->ref;
    uint32_t key = value->selected;
    finish(host, FM_SETTING_COMMITTED, FM_SETTING_UNCHANGED, save_result);
    changed(host, ref, key, FM_SETTING_MOD_APPLY, 0);
}

void HostStockSettingsFinishSave(struct HostStockSettings *host, bool success)
{
    if (!host->pending_save)
        return;
    if (success) {
        host->value[host->save_cell].persisted = host->save_snapshot;
        if (host->save_shape_group) host->value[host->save_peer_cell].persisted = host->save_peer;
        if (host->save_wb_group) {
            host->value[HOST_WB_RED].persisted = host->save_red;
            host->value[HOST_WB_BLUE].persisted = host->save_blue;
        }
    }
    host->save_wb_group = host->save_shape_group = false;
    host->outcomes[host->pending_save % 32].save = success ? FM_SETTING_SAVE_COMMITTED : FM_SETTING_SAVE_FAILED;
    host->pending_save = 0;
}

void HostStockSettingsNative(struct HostStockSettings *host, struct FM_SettingRef ref, uint32_t key,
    enum FM_SettingProvenance provenance, uint64_t recall_identity)
{
    enum HostCell cell = cell_for(host, ref);
    if (cell == HOST_CELL_COUNT)
        return;
    struct HostValue *value = &host->value[cell];
    bool guarded = (host->unresolved & (1u << cell)) != 0;
    bool moved = value->selected != key;
    if (provenance == FM_SETTING_SHOOTING_RESET && host->observer.pre_restore)
        host->observer.pre_restore(host->observer.context, ref);
    *value = (struct HostValue){key, key, key, key, key, true, value->owner + 1};
    host->unresolved &= ~(1u << cell);
    if (!guarded || moved)
        changed(host, ref, key, guarded ? FM_SETTING_RECOVERY : provenance, recall_identity);
}

bool HostStockSettingsBootChoice(struct HostStockSettings *host, const char *name)
{
    if (host->execution != HOST_STARTUP)
        return false;
    for (size_t i = 0; i < host->film_count; ++i) {
        const struct FM_SettingChoice *candidate = &host->films[i];
        if (strcmp(candidate->saved_name, name))
            continue;
        HostStockSettingsNative(host, films, candidate->key, FM_SETTING_BOOT_RESTORE, 0);
        return true;
    }
    return false;
}

uint32_t HostStockSettingsPersistence(const struct HostStockSettings *host, enum HostCell cell)
{
    return host->value[cell].persisted;
}
