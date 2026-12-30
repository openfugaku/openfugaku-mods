#include "fm_stock_film_state.h"

#define BIT(key) (UINT32_C(1) << (key))

static const struct {
    int key;
    const char *name;
    const char *label;
} films[] = {
#define FM_STOCK_FILM(key, name, tag, label) { key, #name, label },
#include "../include/fm_stock_film_names.def"
#undef FM_STOCK_FILM
};

static const char *film_name(int key)
{
    for (size_t i = 0; i < FM_FILM_ROWS; ++i)
        if (films[i].key == key)
            return films[i].name;
    return NULL;
}

int FM_StockSettingsXp5Group(int key)
{
    if (key >= 8 && key <= 11)
        return 7;
    if (key >= 21 && key <= 24)
        return 20;
    return film_name(key) ? key : -1;
}

static bool valid_leaf(int key)
{
    return key != 7 && key != 20 && FM_StockSettingsXp5Group(key) >= 0;
}

void FM_StockSettingsXp5Sample(struct FM_StockFilmState *state, const int *stored, unsigned int count,
                               int effective, uint32_t feature_hidden)
{
    bool resolved = valid_leaf(effective) && count >= 1 && count <= FM_FILM_OCCURRENCES;
    uint32_t protected = resolved ? BIT(effective) : 0;
    for (size_t i = 0; resolved && i < count; ++i) {
        if (valid_leaf(stored[i]))
            protected |= BIT(stored[i]);
        else
            resolved = false;
    }
    if (!state->revision || state->protected != protected || state->selected != stored[0] ||
        state->effective != effective || state->resolved != resolved ||
        state->feature_hidden != feature_hidden)
        ++state->revision;
    state->selected = stored[0];
    state->effective = effective;
    state->resolved = resolved;
    state->protected = protected;
    state->feature_hidden = feature_hidden;
}

uint32_t FM_StockSettingsXp5Hidden(const struct FM_StockFilmState *state)
{
    uint32_t hidden = state->feature_hidden;
    for (size_t i = 0; i < sizeof state->owners / sizeof state->owners[0]; ++i)
        hidden |= state->owners[i].hidden;
    return hidden;
}

/* The film provider below is the X-E5 default. A wiring that also links a fuller
 * provider (stock-settings/xp5/menu-values, which binds FILM SIMULATION, WHITE
 * BALANCE and DYNAMIC RANGE and applies them) replaces it: these definitions are
 * weak, and the film picker functions above stay. */
__attribute__((weak)) const struct FM_StockSetting FM_StockSetting_FilmSimulation = {FM_Setting_FilmSimulation, 0};

__attribute__((weak))
struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{
    (void)settings;
    if (setting != FM_SETTING(FilmSimulation))
        return (struct FM_SettingDescription){0};
    return (struct FM_SettingDescription){
        .support = {
            [FM_SETTING_READ] = FM_SETTING_SUPPORTED,
            [FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED,
            [FM_SETTING_HIDE_CHOICES] = FM_SETTING_SUPPORTED,
            [FM_SETTING_APPLY] = FM_SETTING_UNSUPPORTED,
            [FM_SETTING_PREVIEW] = FM_SETTING_UNSUPPORTED,
            [FM_SETTING_EXTEND] = FM_SETTING_UNSUPPORTED,
            [FM_SETTING_REPORT_CHANGES] = FM_SETTING_UNSUPPORTED,
            [FM_SETTING_HOLD] = FM_SETTING_UNSUPPORTED,
            [FM_SETTING_LIFT] = FM_SETTING_UNSUPPORTED,
        },
        .value_forms = FM_SETTING_VALUE_FORM(FM_SETTING_FILM_NAME),
        .selected_read = true,
        .effective_read = true,
    };
}

static bool live_film(struct FM_SettingRef ref)
{
    return ref.setting == FM_SETTING(FilmSimulation) && ref.instance == FM_SETTING_LIVE &&
        !ref.target && !ref.session;
}

__attribute__((weak))
struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{
    return live_film(ref) ? FM_StockSettings_providerDescribe(settings, ref.setting) :
        (struct FM_SettingDescription){0};
}

__attribute__((weak))
enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
        enum FM_SettingReadContext context, struct FM_SettingRead *out)
{
    const struct FM_StockFilmState *state = settings->state;
    if (!live_film(ref) || context != FM_SETTING_UI_READ)
        return FM_SETTING_READ_DENIED;
    *out = (struct FM_SettingRead){
        .revision = state->revision,
        .choice_count = FM_FILM_ROWS,
        .has_selected = state->resolved,
        .selected = state->resolved ? FM_StockSettingsXp5Group(state->selected) : 0,
        .has_effective = state->resolved,
        .effective = {.form = FM_SETTING_FILM_NAME,
            .film = state->resolved ? film_name(FM_StockSettingsXp5Group(state->effective)) : NULL},
        .availability = {.requested_shown = true, .shown = true, .allowed = state->resolved},
        .unresolved = !state->resolved,
    };
    return FM_SETTING_READ_OK;
}

__attribute__((weak))
enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *settings, struct FM_SettingRef ref,
        FM_SettingRevision revision, size_t index, struct FM_SettingChoice *out, bool availability)
{
    const struct FM_StockFilmState *state = settings->state;
    if (!live_film(ref) || index >= FM_FILM_ROWS)
        return FM_SETTING_READ_INVALID;
    if (revision != state->revision)
        return FM_SETTING_READ_STALE;
    int key = films[index].key;
    bool requested_shown = !(FM_StockSettingsXp5Hidden(state) & BIT(key));
    bool shown = requested_shown || !state->resolved;
    for (int leaf = 0; leaf < 25; ++leaf)
        if ((state->protected & BIT(leaf)) && FM_StockSettingsXp5Group(leaf) == key)
            shown = true;
    *out = (struct FM_SettingChoice){
        .key = key, .saved_name = films[index].name,
        .value = {.form = FM_SETTING_FILM_NAME, .film = films[index].name},
    };
    if (availability)
        out->availability = (struct FM_SettingAvailability){
            .requested_shown = requested_shown, .shown = shown, .allowed = shown,
        };
    for (size_t i = 0; films[index].label[i]; ++i)
        out->presentation.caption.utf8[i] = films[index].label[i];
    return FM_SETTING_READ_OK;
}

__attribute__((weak))
enum FM_SettingReason FM_StockSettings_providerRule(struct FM_StockSettings *settings, struct FM_SettingRef ref,
        const struct FM_SettingRuleRequest *request)
{
    struct FM_StockFilmState *state = settings->state;
    if (!live_film(ref) || !request->owner)
        return FM_SETTING_INVALID_REFERENCE;
    if (request->rule != FM_SETTING_HIDE || !request->choice_only)
        return FM_SETTING_OPERATION_UNSUPPORTED;
    if (request->selection.revision != state->revision)
        return FM_SETTING_STALE_REVISION;
    if (request->selection.key > 24 || !film_name((int)request->selection.key))
        return FM_SETTING_INVALID_CHOICE;

    struct FM_StockFilmOwner *owner = NULL;
    for (size_t i = 0; i < sizeof state->owners / sizeof state->owners[0]; ++i) {
        if (state->owners[i].id == request->owner) {
            owner = &state->owners[i];
            break;
        }
        if (!owner && !state->owners[i].id)
            owner = &state->owners[i];
    }
    if (!request->active && (!owner || !owner->id))
        return FM_SETTING_REASON_NONE;
    if (!owner)
        return FM_SETTING_BUSY;
    uint32_t bit = BIT(request->selection.key);
    uint32_t next = request->active ? owner->hidden | bit : owner->hidden & ~bit;
    if (next != owner->hidden) {
        owner->hidden = next;
        owner->id = next ? request->owner : 0;
        ++state->revision;
    }
    return FM_SETTING_REASON_NONE;
}
