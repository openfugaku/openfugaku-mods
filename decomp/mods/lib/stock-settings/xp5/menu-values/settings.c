/* X-Processor 5 stock settings: the settings stock's still menu lists by
 * name, read and changed the way stock's own screens do.
 *
 * The choices. Stock's menu is a tree of nodes; the node of a setting below
 * the page STOCK_SETTING_MENU_PAGE lists one row per choice, each with the
 * choice's key. STOCK_SETTING_LIST_INFO(page, setting, info) writes the row
 * count to info[0], and STOCK_SETTING_ROW(page, setting, row, out) writes
 * the row's key to out[0] and stock's availability of it to out[1]: 0 or 1
 * when the choice may be taken, 2 when stock holds it, 3 when stock hides
 * it. A choice is offered when stock does not hide it and names.c has a
 * name for its key.
 *
 * The value. STOCK_SETTING_VALUE_GET(setting) answers the key of the choice
 * stock's menu shows for the setting; for FILM SIMULATION in a still mode
 * that is the film in use, which the film dial or a recalled custom setting
 * may have decided.
 *
 * A change. STOCK_SETTING_CHANGE(setting, key, source, 0) writes stock's one
 * pending UI command, "change a setting", and STOCK_SETTING_CHANGE_RUN()
 * hands the pending command to the state machine that changes settings from
 * the shooting display: it stores the value, applies it to the live state,
 * recomputes what depends on it and asks the camera side, whose replies
 * (UI messages) move the machine on until it is at rest again. Stock's
 * shooting code makes the same pair of calls with the source
 * STOCK_SETTING_CHANGE_SOURCE, from a key handler; the replies are handled
 * by stock's shooting display itself, which runs the same step for them in
 * every pass of its UI loop, so this part runs the step once and never for
 * a reply.
 *
 * Two things stock's UI loop does around a key handler are this part's and
 * its caller's to keep, because an apply runs inside the loop's receive (a
 * key filter of fm_input.h, or work posted to the UI task) and not in a
 * handler the loop dispatched:
 *
 * - The step takes the command and leaves it written; the loop clears it
 *   before its next receive, with STOCK_SETTING_COMMAND and five zeros.
 *   Left written, the next message stock dispatches finds the command
 *   again, the step drops it because the machine works, and the camera
 *   side's reply in that message is lost. The part makes the loop's call
 *   itself right after the step.
 * - The machine's start marks the loop as waiting for the camera side, and
 *   the loop must start a new pass to receive in that mode. The key part
 *   that delivers the messages does that (lib/input/xp5,
 *   FM_InputXp5_afterFilters); a caller on another body's key part needs
 *   the same.
 *
 * The machine's state is the 16-bit word at
 * STOCK_SETTING_CHANGE_STATE, zero at rest; a command given to a machine
 * that is not at rest is dropped, so an apply is refused then. The machine
 * is the shooting display's: a setting is allowed only while the 16-bit
 * state word of stock's shooting screen (STOCK_SETTING_SCREEN_STATE) holds
 * the value of the display at rest (STOCK_SETTING_SCREEN_SHOOTING), which it
 * does not in stock's menus, in playback or while stock works on a key.
 *
 * A setting's own row. The page's node (its setting number is
 * STOCK_SETTING_MENU_PAGE_SETTING) lists the settings as rows, and
 * STOCK_SETTING_ROW answers stock's availability of a row the same way: a
 * setting stock holds (FILM SIMULATION while the film dial is off C) is
 * read here and not allowed.
 *
 * Every function here runs on stock's UI task. */
#include <stddef.h>
#include "../../include/target/fm_stock_settings_provider.h"
#include "change.h"
#include "names.h"
#include "stock_settings_xp5_menu_values_target.generated.h"

typedef int (*list_info_fn)(int page, int setting, uint32_t *info);
typedef int (*row_fn)(uint32_t page, uint32_t setting, uint32_t row, uint32_t *out);
typedef int (*value_get_fn)(int setting);
typedef int (*iso_auto_fn)(int way, int key);
typedef int (*iso_auto_key_fn)(uint32_t record_mode);
typedef void (*change_fn)(uint32_t setting, uint32_t key, uint32_t source, uint32_t action);
typedef int (*change_run_fn)(void);
typedef int (*command_fn)(uint32_t command, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4);

enum {
    ROW_LIMIT = 32,
    AVAILABILITY_HELD = 2,
    AVAILABILITY_HIDDEN = 3,
    OUTCOMES = 4,
};

struct Binding {
    enum FM_SettingId id;
    uint32_t setting;
    /* The key of the setting's row in the page. */
    uint32_t row;
    enum FM_SettingValueForm form;
    const struct FM_StockSettingsXp5Name *names;
    const unsigned int *name_count;
};

static const struct Binding bindings[] = {
    {FM_Setting_FilmSimulation, STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_FILM_SIMULATION,
     STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_FILM_SIMULATION_ROW, FM_SETTING_FILM_NAME, FM_StockSettingsXp5_filmNames, &FM_StockSettingsXp5_filmNameCount},
    {FM_Setting_WhiteBalance, STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_WHITE_BALANCE,
     STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_WHITE_BALANCE_ROW, FM_SETTING_NAME, FM_StockSettingsXp5_whiteBalanceNames,
     &FM_StockSettingsXp5_whiteBalanceNameCount},
    {FM_Setting_DynamicRange, STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_DYNAMIC_RANGE,
     STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_DYNAMIC_RANGE_ROW, FM_SETTING_NAME, FM_StockSettingsXp5_dynamicRangeNames,
     &FM_StockSettingsXp5_dynamicRangeNameCount},
};
enum { BINDINGS = sizeof bindings / sizeof bindings[0] };

/* The settings bound here, as the symbols a reference names (the service
 * links only the settings an image names). Each is found by its number. */
FM_STOCK_SETTING_DEFINE(FilmSimulation, 0)
FM_STOCK_SETTING_DEFINE(WhiteBalance, 0)
FM_STOCK_SETTING_DEFINE(DynamicRange, 0)

/* The offered list of one setting as the latest read found it. A read that
 * finds another list gives it the next revision. */
struct Offered {
    FM_SettingRevision revision;
    uint8_t count;
    uint8_t key[ROW_LIMIT];
    uint8_t held[ROW_LIMIT];
};

struct Outcome {
    FM_SettingToken token;
    const struct Binding *binding;
    uint32_t key;
    enum FM_SettingCompletion completion;
};

struct FM_StockSettings {
    struct Offered offered[BINDINGS];
    FM_SettingRevision revisions;
    struct Outcome outcome[OUTCOMES];
    FM_SettingToken tokens;
};

static struct FM_StockSettings service;

/* For checks and emulator runs (change.h). */
struct FM_StockSettingsXp5State FM_StockSettingsXp5_state;

uint16_t FM_StockSettingsXp5_changeState(void)
{
    return *(const volatile uint16_t *)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_STATE;
}

int FM_StockSettingsXp5_shootingScreen(void)
{
    return *(const volatile uint16_t *)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_SCREEN_STATE
        == STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_SCREEN_SHOOTING;
}

/* The key stock's menu shows: stock's value routine's answer, but for ISO,
 * where a key the routine STOCK_MENU_ISO_AUTO calls automatic stands for
 * the AUTO profile of the camera's mode, STOCK_MENU_ISO_AUTO_KEY(record
 * mode word), as stock's menu picks its selected key (and the catalog,
 * lib/stock-menu/xp5). */
uint32_t FM_StockSettingsXp5_shown(uint32_t setting)
{
    const int key = ((value_get_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_VALUE_GET)((int)setting);
    if (setting == STOCK_SETTINGS_XP5_MENU_VALUES_SETTING_ISO &&
        ((iso_auto_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_MENU_ISO_AUTO)(0, key))
        return (uint32_t)((iso_auto_key_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_MENU_ISO_AUTO_KEY)(
            *(const volatile uint32_t *)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_RECORD_MODE);
    return (uint32_t)key;
}

void FM_StockSettingsXp5_start(uint32_t setting, uint32_t key, uint32_t source)
{
    struct FM_StockSettingsXp5State *state = &FM_StockSettingsXp5_state;
    state->last_setting = setting;
    state->last_key = key;
    ((change_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE)(
        setting, key, source, 0);
    state->last_run =
        ((change_run_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_RUN)();
    state->last_state = FM_StockSettingsXp5_changeState();
    /* The step took the command; clear it as the UI loop does after a pass. */
    (void)((command_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_COMMAND)(0, 0, 0, 0, 0);
}

static const struct Binding *binding_for(const struct FM_StockSetting *setting)
{
    unsigned int index;
    for (index = 0; setting && index < BINDINGS; ++index)
        if (bindings[index].id == setting->id)
            return &bindings[index];
    return NULL;
}

static const struct FM_StockSettingsXp5Name *name_for(const struct Binding *binding, uint32_t key)
{
    unsigned int index;
    for (index = 0; index < *binding->name_count; ++index)
        if (binding->names[index].key == key)
            return &binding->names[index];
    return NULL;
}

static struct FM_SettingValue value_of(const struct Binding *binding,
                                       const struct FM_StockSettingsXp5Name *name)
{
    struct FM_SettingValue value = {.form = binding->form};
    if (binding->form == FM_SETTING_FILM_NAME)
        value.film = name->name;
    else
        value.name = name->name;
    return value;
}

static int stock_row(uint32_t setting, uint32_t row, uint32_t *out)
{
    return ((row_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_ROW)(
        STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_MENU_PAGE, setting, row, out);
}

static uint32_t stock_rows(uint32_t setting)
{
    uint32_t info[6] = {0};
    return ((list_info_fn)(uintptr_t)STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_LIST_INFO)(
        STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_MENU_PAGE, (int)setting, info) ? info[0] : 0;
}

/* Stock's availability of the setting's row in the page; hidden when the
 * page has no such row. */
static uint32_t row_availability(const struct Binding *binding)
{
    uint32_t rows = stock_rows(STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_MENU_PAGE_SETTING), row;
    for (row = 0; row < rows; ++row) {
        uint32_t out[4] = {0};
        if (!stock_row(STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_MENU_PAGE_SETTING, row, out))
            break;
        if (out[0] == binding->row)
            return out[1];
    }
    return AVAILABILITY_HIDDEN;
}

static uint32_t stock_key(const struct Binding *binding)
{
    return FM_StockSettingsXp5_shown(binding->setting);
}

/* Reads stock's list of the setting into its record. */
static struct Offered *refresh(struct FM_StockSettings *settings, const struct Binding *binding)
{
    struct Offered *offered = &settings->offered[binding - bindings];
    struct Offered fresh = {0};
    uint32_t row, rows = stock_rows(binding->setting);
    unsigned int index;
    int same;
    for (row = 0; row < rows && fresh.count < ROW_LIMIT; ++row) {
        uint32_t out[4] = {0};
        if (!stock_row(binding->setting, row, out))
            break;
        if (out[1] == AVAILABILITY_HIDDEN || !name_for(binding, out[0]))
            continue;
        fresh.key[fresh.count] = (uint8_t)out[0];
        fresh.held[fresh.count] = out[1] == AVAILABILITY_HELD;
        ++fresh.count;
    }
    same = offered->revision && offered->count == fresh.count;
    for (index = 0; same && index < fresh.count; ++index)
        same = offered->key[index] == fresh.key[index] && offered->held[index] == fresh.held[index];
    if (!same) {
        fresh.revision = ++settings->revisions;
        *offered = fresh;
    }
    return offered;
}

struct FM_SettingDescription FM_StockSettings_providerDescribe(const struct FM_StockSettings *settings,
    const struct FM_StockSetting *setting)
{
    struct FM_SettingDescription result = {0};
    const struct Binding *binding = binding_for(setting);
    size_t operation;
    (void)settings;
    if (!binding)
        return result;
    for (operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        result.support[operation] = FM_SETTING_UNSUPPORTED;
    result.support[FM_SETTING_READ] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_CHOICES] = FM_SETTING_SUPPORTED;
    result.support[FM_SETTING_APPLY] = FM_SETTING_SUPPORTED;
    result.value_forms = FM_SETTING_VALUE_FORM(binding->form);
    result.witness = FM_SETTING_WITNESS_STORED | FM_SETTING_WITNESS_SHOOTING;
    result.selected_read = true;
    result.effective_read = true;
    return result;
}

struct FM_SettingDescription FM_StockSettings_providerDescribeRef(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref)
{
    struct FM_SettingDescription result = {0};
    size_t operation;
    if (ref.instance == FM_SETTING_LIVE || !binding_for(ref.setting))
        return FM_StockSettings_providerDescribe(settings, ref.setting);
    for (operation = 0; operation < FM_SETTING_OPERATION_COUNT; ++operation)
        result.support[operation] = FM_SETTING_UNSUPPORTED;
    return result;
}

enum FM_SettingReadResult FM_StockSettings_providerRead(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, enum FM_SettingReadContext context, struct FM_SettingRead *out)
{
    const struct Binding *binding = binding_for(ref.setting);
    const struct FM_StockSettingsXp5Name *name;
    const struct Offered *offered;
    unsigned int index;
    uint32_t key, row;
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return FM_SETTING_READ_INVALID;
    if (context != FM_SETTING_UI_READ && context != FM_SETTING_VALUE_READ)
        return FM_SETTING_READ_DENIED;
    ++FM_StockSettingsXp5_state.reads;
    /* The record of the list is the service's own bookkeeping. */
    offered = refresh((struct FM_StockSettings *)(uintptr_t)settings, binding);
    row = row_availability(binding);
    FM_StockSettingsXp5_state.last_row_availability = row;
    *out = (struct FM_SettingRead){
        .revision = offered->revision,
        .choice_count = offered->count,
        .availability = {.requested_shown = row != AVAILABILITY_HIDDEN,
                         .shown = row != AVAILABILITY_HIDDEN,
                         .allowed = row < AVAILABILITY_HELD && FM_StockSettingsXp5_shootingScreen()},
    };
    key = stock_key(binding);
    name = name_for(binding, key);
    if (!name) {
        out->unresolved = true;
        return FM_SETTING_READ_OK;
    }
    out->has_effective = true;
    out->effective = value_of(binding, name);
    out->has_effective_key = true;
    out->effective_key = key;
    for (index = 0; index < offered->count; ++index)
        if (offered->key[index] == name->row) {
            out->has_selected = true;
            out->selected = name->row;
            break;
        }
    return FM_SETTING_READ_OK;
}

enum FM_SettingReadResult FM_StockSettings_providerChoice(const struct FM_StockSettings *settings,
    struct FM_SettingRef ref, FM_SettingRevision requested, size_t index, struct FM_SettingChoice *out,
    bool availability)
{
    const struct Binding *binding = binding_for(ref.setting);
    const struct FM_StockSettingsXp5Name *name;
    const struct Offered *offered;
    (void)availability;
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return FM_SETTING_READ_INVALID;
    offered = &settings->offered[binding - bindings];
    if (!offered->revision || requested != offered->revision)
        return FM_SETTING_READ_STALE;
    if (index >= offered->count)
        return FM_SETTING_READ_INVALID;
    name = name_for(binding, offered->key[index]);
    *out = (struct FM_SettingChoice){
        .key = offered->key[index],
        .saved_name = name->saved_name,
        .value = value_of(binding, name),
        .availability = {.requested_shown = true, .shown = true, .allowed = !offered->held[index]},
    };
    return FM_SETTING_READ_OK;
}

static struct FM_SettingRequest answer(enum FM_SettingAdmission admission, enum FM_SettingReason reason,
                                       FM_SettingToken token)
{
    return (struct FM_SettingRequest){admission, reason, token};
}

/* Stock shows the choice asked for: its key, or a member of the group the
 * key is the menu row of. */
static int shows(const struct Binding *binding, uint32_t key)
{
    const struct FM_StockSettingsXp5Name *name = name_for(binding, stock_key(binding));
    return name && (name->key == key || name->row == key);
}

/* A change whose machine is back at rest is decided by what stock shows. */
static void settle(struct Outcome *outcome)
{
    if (!outcome->token || outcome->completion != FM_SETTING_PENDING || FM_StockSettingsXp5_changeState())
        return;
    if (shows(outcome->binding, outcome->key)) {
        outcome->completion = FM_SETTING_COMMITTED;
        ++FM_StockSettingsXp5_state.committed;
    } else {
        outcome->completion = FM_SETTING_FAILED;
        ++FM_StockSettingsXp5_state.failed;
    }
}

struct FM_SettingRequest FM_StockSettings_providerApply(struct FM_StockSettings *settings,
    struct FM_SettingRef ref, struct FM_SettingSelection selection)
{
    struct FM_StockSettingsXp5State *state = &FM_StockSettingsXp5_state;
    const struct Binding *binding = binding_for(ref.setting);
    const struct Offered *offered;
    struct Outcome *outcome;
    unsigned int index;
    if (!binding || ref.instance != FM_SETTING_LIVE)
        return answer(FM_SETTING_REJECTED, FM_SETTING_INVALID_REFERENCE, 0);
    offered = &settings->offered[binding - bindings];
    if (!offered->revision || selection.revision != offered->revision)
        return answer(FM_SETTING_REJECTED, FM_SETTING_STALE_REVISION, 0);
    for (index = 0; index < offered->count && offered->key[index] != selection.key; ++index) {}
    if (index == offered->count)
        return answer(FM_SETTING_REJECTED, FM_SETTING_INVALID_CHOICE, 0);
    if (offered->held[index])
        return answer(FM_SETTING_REJECTED, FM_SETTING_DISALLOWED, 0);
    if (!FM_StockSettingsXp5_shootingScreen()) {
        ++state->refused_screen;
        return answer(FM_SETTING_REFUSED, FM_SETTING_PUBLICATION_BLOCKED, 0);
    }
    if (FM_StockSettingsXp5_changeState()) {
        ++state->refused_busy;
        return answer(FM_SETTING_REFUSED, FM_SETTING_BUSY, 0);
    }
    /* The machine is at rest, so every earlier change is decided. */
    for (index = 0; index < OUTCOMES; ++index)
        settle(&settings->outcome[index]);
    outcome = &settings->outcome[settings->tokens % OUTCOMES];
    *outcome = (struct Outcome){++settings->tokens, binding, selection.key, FM_SETTING_PENDING};
    ++state->applies;
    FM_StockSettingsXp5_start(binding->setting, selection.key, STOCK_SETTINGS_XP5_MENU_VALUES_STOCK_SETTING_CHANGE_SOURCE);
    return answer(FM_SETTING_ACCEPTED, FM_SETTING_REASON_NONE, outcome->token);
}

bool FM_StockSettings_providerOutcome(const struct FM_StockSettings *settings, FM_SettingToken token,
    struct FM_SettingOutcome *out)
{
    struct FM_StockSettings *own = (struct FM_StockSettings *)(uintptr_t)settings;
    unsigned int index;
    for (index = 0; index < OUTCOMES; ++index) {
        struct Outcome *outcome = &own->outcome[index];
        if (outcome->token != token)
            continue;
        settle(outcome);
        *out = (struct FM_SettingOutcome){
            .completion = outcome->completion,
            /* A change stock did not take leaves what stock shows. */
            .failure = FM_SETTING_UNCHANGED,
            /* Stock keeps its settings itself; the change stores the value. */
            .save = outcome->completion == FM_SETTING_COMMITTED ? FM_SETTING_SAVE_COMMITTED
                : outcome->completion == FM_SETTING_PENDING ? FM_SETTING_SAVE_PENDING
                : FM_SETTING_SAVE_NONE,
        };
        return true;
    }
    return false;
}

/* Every other operation is unsupported in the description, so the service
 * refuses it itself and never reaches the functions below. */
static struct FM_SettingRequest unsupported(void)
{
    return answer(FM_SETTING_REJECTED, FM_SETTING_OPERATION_UNSUPPORTED, 0);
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

struct FM_StockSettings *FM_StockSettingsBody(void)
{
    return &service;
}
