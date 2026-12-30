#include "fm_actions_stock.h"
#include "stock_settings_host.h"

#include <assert.h>
#include <string.h>

static enum FM_ActionCompletion outcome(FM_ActionToken token)
{
    enum FM_ActionCompletion result;
    assert(FM_ActionsOutcome(token, &result));
    return result;
}

static bool active;
static unsigned int applied, cleared;

static bool ext_option(void *unused, size_t index, struct FM_ActionChoice *out)
{
    (void)unused;
    if (index)
        return false;
    *out = (struct FM_ActionChoice){.key = 7, .native_key = 1, .allowed = true, .saved_name = "extended"};
    return true;
}

static bool ext_current(void *unused, struct FM_ActionRef ref, uint32_t *key)
{
    (void)unused;
    (void)ref;
    *key = 7;
    return active;
}

static void ext_clear(void *unused, struct FM_ActionRef ref)
{
    (void)unused;
    (void)ref;
    active = false;
    ++cleared;
}

static enum FM_ActionAdmission ext_apply(void *unused, struct FM_ActionRef ref, uint32_t key, FM_ActionToken token)
{
    (void)unused;
    (void)ref;
    assert(key == 7);
    active = true;
    ++applied;
    assert(FM_ActionsComplete(token, FM_ACTION_COMMITTED));
    return FM_ACTION_ACCEPTED;
}

static const struct FM_ActionExtender extension = {.target_name = "film", .option_count = 1,
    .option = ext_option, .current = ext_current, .clear = ext_clear, .apply = ext_apply};

int main(void)
{
    struct HostStockSettings host;
    HostStockSettingsInit(&host);
    static const struct FM_StockActionBinding bindings[] = {
        {20, {FM_SETTING(FilmSimulation), FM_SETTING_LIVE, 0, 0}, "film", "FILM SIMULATION",
            FM_ACTION_DESTINATION_Q, FM_ACTION_CHOICE},
        {21, {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, 1, 0}, "fn-1", "Fn 1", FM_ACTION_DESTINATION_FN, FM_ACTION_CHOICE},
        {21, {FM_SETTING(FnAssignment), FM_SETTING_FUNCTION_BUTTON, 2, 0}, "fn-2", "Fn 2", FM_ACTION_DESTINATION_FN, FM_ACTION_CHOICE},
    };
    struct FM_StockActionBinding duplicate[] = {bindings[0], bindings[1]};
    duplicate[1].name = duplicate[0].name;
    assert(!FM_ActionsAttachStock(&host.service, duplicate, 2));
    assert(!FM_ActionsFind("film").declaration);
    assert(FM_ActionsAttachStock(&host.service, bindings, sizeof bindings / sizeof bindings[0]));
    const struct FM_ActionRef film = FM_ActionsFind("film");
    const struct FM_ActionRef fn = FM_ActionsFind("fn-2");
    assert(film.declaration == 20 && fn.declaration == 21 && fn.instance == 2);
    const unsigned int both = FM_ACTION_DESTINATION_Q | FM_ACTION_DESTINATION_FN;
    assert(!FM_ActionsNext((struct FM_ActionRef){0}, 0).declaration);
    struct FM_ActionRef next = FM_ActionsNext((struct FM_ActionRef){0}, both);
    assert(next.declaration == film.declaration && next.instance == film.instance);
    next = FM_ActionsNext(next, both);
    assert(next.declaration == 21 && next.instance == 1);
    next = FM_ActionsNext(next, both);
    assert(next.declaration == fn.declaration && next.instance == fn.instance);
    assert(!FM_ActionsNext(next, both).declaration);
    assert(!FM_ActionsNext(film, FM_ACTION_DESTINATION_Q).declaration);
    assert(!FM_ActionsEnabled((struct FM_ActionRef){21, 3}));
    struct FM_ActionDescription description;
    struct FM_ActionChoice choice;
    assert(FM_ActionsDescribe(film, &description) && description.previews && description.current == 1);
    assert(FM_ActionsOptionByName(film, description.revision, "classic", &choice) && choice.key == 2);
    assert(!strcmp(choice.saved_name, "classic"));

    struct FM_ActionSelection second = {2, description.revision};
    struct FM_ActionRequest request = FM_ActionsApply(film, second);
    assert(request.admission == FM_ACTION_ACCEPTED && outcome(request.token) == FM_ACTION_PENDING);
    assert(HostStockSettingsDispatch(&host));
    assert(host.value[HOST_LIVE].processing == 2 && host.value[HOST_LIVE].published == 1);
    HostStockSettingsComplete(&host, HOST_RESTORE_PENDING);
    FM_ActionsSyncStock();
    assert(outcome(request.token) == FM_ACTION_PENDING);
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    FM_ActionsSyncStock();
    assert(outcome(request.token) == FM_ACTION_COMMITTED && host.value[HOST_LIVE].published == 2);
    FM_ActionsRelease(request.token);

    FM_ActionSession preview;
    assert(FM_ActionsBegin(film, &preview) == FM_ACTION_ACCEPTED);
    assert(FM_ActionsPreview(preview, (struct FM_ActionSelection){1, description.revision}) == FM_ACTION_ACCEPTED);
    assert(HostStockSettingsDispatch(&host));
    assert(FM_ActionsCancel(preview) == FM_ACTION_RESTORING && !FM_ActionsCanTakeOver());
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    FM_ActionsSyncStock();
    assert(FM_ActionsCanTakeOver() && host.value[HOST_LIVE].processing == 2);
    assert(host.value[HOST_LIVE].persisted == 2 && !host.preview);

    assert(FM_ActionsBegin(film, &preview) == FM_ACTION_ACCEPTED);
    request = FM_ActionsCommit(preview, (struct FM_ActionSelection){1, description.revision});
    assert(request.admission == FM_ACTION_ACCEPTED && !FM_ActionsCanTakeOver());
    assert(HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_RESTORED);
    FM_ActionsSyncStock();
    assert(outcome(request.token) == FM_ACTION_FAILED && FM_ActionsCanTakeOver());
    assert(!host.preview);
    FM_ActionsRelease(request.token);

    /* An extension applies its native stand-in through stock first. */
    assert(FM_ActionsExtend(&extension));
    assert(FM_ActionsDescribe(film, &description));
    assert(FM_ActionsOptionByName(film, description.revision, "extended", &choice) && choice.extension);
    request = FM_ActionsApply(film, (struct FM_ActionSelection){choice.key, description.revision});
    assert(request.admission == FM_ACTION_ACCEPTED && outcome(request.token) == FM_ACTION_PENDING);
    assert(HostStockSettingsDispatch(&host) && host.value[HOST_LIVE].processing == 1 && !applied);
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    FM_ActionsSyncStock();
    assert(outcome(request.token) == FM_ACTION_COMMITTED && applied == 1 && active && !cleared);
    assert(FM_ActionsDescribe(film, &description) && description.current == choice.key);
    FM_ActionKey current;
    assert(FM_ActionsCurrent(film, &current) && current == choice.key);
    FM_ActionsRelease(request.token);

    /* A native choice clears the extension. */
    request = FM_ActionsApply(film, (struct FM_ActionSelection){2, description.revision});
    assert(request.admission == FM_ACTION_ACCEPTED && HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_WITNESSED);
    FM_ActionsSyncStock();
    assert(outcome(request.token) == FM_ACTION_COMMITTED && !active && cleared == 1);
    assert(FM_ActionsCurrent(film, &current) && current == 2);
    FM_ActionsRelease(request.token);

    /* A stand-in stock does not commit leaves the extension off. */
    assert(FM_ActionsDescribe(film, &description));
    request = FM_ActionsApply(film, (struct FM_ActionSelection){choice.key, description.revision});
    assert(request.admission == FM_ACTION_ACCEPTED && HostStockSettingsDispatch(&host));
    HostStockSettingsComplete(&host, HOST_RESTORED);
    FM_ActionsSyncStock();
    assert(outcome(request.token) == FM_ACTION_FAILED && !active && applied == 1);
    FM_ActionsRelease(request.token);
    return 0;
}
