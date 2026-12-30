#include "actions_host.h"
#include "fm_action_source.h"

#include <assert.h>
#include <string.h>

static const struct FM_ActionRef value = {HOST_VALUE, HOST_INSTANCE};
static const struct FM_ActionRef held = {HOST_HELD, HOST_INSTANCE};
static unsigned int completed, changed, restored, native_chosen;
static enum FM_ActionCompletion last_completion;
static enum FM_ActionRestore last_restore;

static void on_changed(void *context, struct FM_ActionRef ref)
{
    (void)context;
    assert(!ref.declaration || FM_ActionsName(ref));
    ++changed;
}

static void on_completed(void *context, FM_ActionToken token, enum FM_ActionCompletion result)
{
    enum FM_ActionCompletion observed;
    (void)context;
    assert(FM_ActionsOutcome(token, &observed) && observed == result);
    assert(result != FM_ACTION_PENDING);
    ++completed;
    last_completion = result;
}

static void on_native_chosen(void *context, struct FM_ActionRef ref)
{
    (void)context;
    if (ref.declaration == value.declaration)
        ++native_chosen;
}

static void on_restored(void *context, FM_ActionSession session, enum FM_ActionRestore result)
{
    (void)context;
    assert(session && FM_ActionsCanTakeOver());
    if (result == FM_ACTION_RESTORED)
        assert(host_value.shown == host_value.committed);
    ++restored;
    last_restore = result;
}

static struct FM_ActionSelection selection(FM_ActionKey key)
{
    return (struct FM_ActionSelection){key, host_value.revision};
}

static void expect(struct FM_ActionRequest request, enum FM_ActionCompletion result)
{
    enum FM_ActionCompletion observed;
    assert(request.admission == FM_ACTION_ACCEPTED && request.token);
    assert(FM_ActionsOutcome(request.token, &observed) && observed == result);
    if (result != FM_ACTION_PENDING) {
        assert(!FM_ActionsComplete(request.token, result));
        FM_ActionsRelease(request.token);
        assert(!FM_ActionsOutcome(request.token, &observed));
    }
}

static void identity_and_choices(void)
{
    struct FM_ActionDescription desc;
    struct FM_ActionChoice choice;
    const struct FM_ActionRef start = {0};
    assert(!FM_ActionsRegisterRange(0, HOST_VALUE));
    assert(!FM_ActionsRegisterRange(HOST_VALUE, HOST_HELD));
    assert(!FM_ActionsRegisterRange(HOST_HELD + 1, HOST_VALUE - 1));
    assert(!FM_ActionsName(value) && !FM_ActionsDescribe(value, &desc));
    assert(!FM_ActionsFind("snapshot-value").declaration);
    assert(!FM_ActionsNext(start, FM_ACTION_DESTINATION_Q).declaration);

    /* Register the later declaration first. The earlier one remains inaccessible. */
    assert(FM_ActionsRegisterRange(HOST_VALUE, HOST_VALUE));
    assert(!FM_ActionsRegisterRange(HOST_VALUE, HOST_VALUE + 1));
    assert(!FM_ActionsEnabled(held) && !FM_ActionsFind("held").declaration);
    assert(FM_ActionsNext(start, FM_ACTION_DESTINATION_Q).declaration == HOST_VALUE);
    host_held.name = "snapshot-value";
    assert(!FM_ActionsRegisterRange(HOST_HELD, HOST_HELD));
    host_held.name = "held";
    assert(FM_ActionsRegisterRange(HOST_HELD, HOST_HELD));
    assert(FM_ActionsFind("snapshot-value").instance == HOST_INSTANCE);
    assert(!FM_ActionsFind("other-camera").declaration);
    host_held.name = "snapshot-value";
    assert(!FM_ActionsFind("snapshot-value").declaration);
    host_held.name = "held";
    assert(FM_ActionsNext(start, FM_ACTION_DESTINATION_Q).declaration == HOST_HELD);
    assert(FM_ActionsNext((struct FM_ActionRef){HOST_HELD, HOST_INSTANCE - 1},
                          FM_ACTION_DESTINATION_Q).declaration == HOST_HELD);
    assert(FM_ActionsNext((struct FM_ActionRef){HOST_VALUE - 1, UINT64_MAX},
                          FM_ACTION_DESTINATION_Q).declaration == HOST_VALUE);
    assert(FM_ActionsNext(held, FM_ACTION_DESTINATION_Q).declaration == HOST_VALUE);
    assert(!FM_ActionsNext(value, FM_ACTION_DESTINATION_Q).declaration);
    assert(!FM_ActionsNext(start, FM_ACTION_DESTINATION_FN).declaration);

    assert(FM_ActionsEnabled(value) && !strcmp(FM_ActionsName(value), "snapshot-value"));
    assert(host_value.descriptions == 0 && host_value.options == 0);
    ++host_value.instance;
    assert(!FM_ActionsName(value) && !FM_ActionsEnabled(value));
    assert(FM_ActionsApply(value, selection(HOST_ON)).admission == FM_ACTION_REJECTED);
    assert(FM_ActionsFind("snapshot-value").instance == HOST_INSTANCE + 1);
    --host_value.instance;

    assert(FM_ActionsDescribe(value, &desc) && desc.option_count == 2 && desc.revision == 1);
    assert(FM_ActionsOptionByName(value, desc.revision, "42", &choice) && choice.key == HOST_ON);
    assert(FM_ActionsOptionByName(value, desc.revision, "on", &choice) && choice.key == HOST_ON);
    assert(!FM_ActionsOptionByName(value, desc.revision, "042", &choice));
    assert(FM_ActionsOptionByKey(value, selection(HOST_OFF), &choice) && !strcmp(choice.saved_name, "off"));
    const struct FM_ActionSelection stale = selection(HOST_OFF);
    ++host_value.revision;
    assert(!FM_ActionsOption(value, stale.revision, 0, &choice));
    assert(FM_ActionsApply(value, stale).admission == FM_ACTION_REJECTED);
    host_value.collide_native = true;
    assert(FM_ActionsDescribe(value, &desc) && desc.option_count == 0 && desc.withheld_count == 2);
    assert(!FM_ActionsOptionByName(value, desc.revision, "off", &choice));
    assert(!FM_ActionsOptionByKey(value, selection(HOST_OFF), &choice));
    host_value.collide_native = false;
    ++host_value.revision;
}

static void apply_and_held(void)
{
    const unsigned int completion_base = completed;
    host_value.disabled = true;
    assert(FM_ActionsApply(value, selection(HOST_ON)).admission == FM_ACTION_REFUSED);
    assert(FM_ActionsApply(value, selection(0)).admission == FM_ACTION_REJECTED);
    host_value.disabled = false;
    host_value.refuse = true;
    assert(FM_ActionsApply(value, selection(HOST_ON)).admission == FM_ACTION_REFUSED);
    host_value.refuse = false;
    assert(host_value.committed == HOST_OFF && host_value.saves == 0 && completed == completion_base);

    host_value.defer = true;
    const struct FM_ActionRequest first = FM_ActionsApply(value, selection(HOST_ON));
    expect(first, FM_ACTION_PENDING);
    FM_ActionsRelease(first.token);
    const struct FM_ActionRequest second = FM_ActionsApply(value, selection(HOST_OFF));
    expect(first, FM_ACTION_SUPERSEDED);
    expect(second, FM_ACTION_PENDING);
    assert(completed == completion_base + 1 && last_completion == FM_ACTION_SUPERSEDED);
    host_finish(FM_ACTION_FAILED);
    expect(second, FM_ACTION_FAILED);
    assert(host_value.committed == HOST_OFF && host_value.saves == 0);

    host_value.defer = false;
    expect(FM_ActionsApply(value, selection(HOST_ON)), FM_ACTION_COMMITTED);
    assert(host_value.committed == HOST_ON && host_value.saves == 1);
    expect(FM_ActionsApply(held, (struct FM_ActionSelection){FM_ACTION_NO_KEY, 0}), FM_ACTION_COMMITTED);
    assert(host_value.saves == 1);
    assert(completed == completion_base + 4);
    assert(!FM_ActionsComplete(0, FM_ACTION_COMMITTED));

    assert(FM_ActionsHeld(value, FM_ACTION_PRESS) == FM_ACTION_REJECTED);
    host_held.deny = true;
    assert(FM_ActionsHeld(held, FM_ACTION_PRESS) == FM_ACTION_REFUSED);
    assert(FM_ActionsHeld(held, FM_ACTION_HOLD) == FM_ACTION_ACCEPTED);
    assert(FM_ActionsHeld(held, FM_ACTION_RELEASE) == FM_ACTION_ACCEPTED);
    assert(FM_ActionsHeld(held, FM_ACTION_CANCEL) == FM_ACTION_ACCEPTED);
    assert(host_held.count == 4 && host_held.phases[0] == FM_ACTION_PRESS &&
        host_held.phases[1] == FM_ACTION_HOLD && host_held.phases[2] == FM_ACTION_RELEASE &&
        host_held.phases[3] == FM_ACTION_CANCEL);
    assert(FM_ActionsHeld((struct FM_ActionRef){HOST_HELD, 0}, FM_ACTION_RELEASE) == FM_ACTION_REJECTED);
    host_held.deny = false;
}

static void previews(void)
{
    FM_ActionSession open, other;
    const unsigned int saves = host_value.saves;
    assert(FM_ActionsBegin(held, &open) == FM_ACTION_REJECTED);
    assert(FM_ActionsBegin(value, &open) == FM_ACTION_ACCEPTED && open);
    assert(!FM_ActionsCanTakeOver() && FM_ActionsBegin(value, &other) == FM_ACTION_REFUSED && !other);
    assert(FM_ActionsPreview(open, selection(HOST_OFF)) == FM_ACTION_ACCEPTED);
    assert(host_value.shown == HOST_OFF && host_value.committed == HOST_ON && host_value.saves == saves);
    const struct FM_ActionSelection stale = selection(HOST_ON);
    ++host_value.revision;
    assert(FM_ActionsPreview(open, stale) == FM_ACTION_REJECTED);
    assert(FM_ActionsCommit(open, stale).admission == FM_ACTION_REJECTED);
    host_value.refuse = true;
    assert(FM_ActionsCommit(open, selection(HOST_ON)).admission == FM_ACTION_REFUSED);
    assert(!FM_ActionsCanTakeOver() && host_value.shown == HOST_OFF);
    host_value.refuse = false;

    host_value.defer = true;
    const struct FM_ActionRequest detached = FM_ActionsCommit(open, selection(HOST_ON));
    expect(detached, FM_ACTION_PENDING);
    assert(host_value.requested == HOST_ON && host_value.shown == HOST_OFF);
    assert(FM_ActionsCancel(open) == FM_ACTION_RESTORE_FAILED);
    assert(FM_ActionsBegin(value, &other) == FM_ACTION_REFUSED && !FM_ActionsCanTakeOver());
    host_finish(FM_ACTION_COMMITTED);
    assert(FM_ActionsCanTakeOver() && host_value.shown == HOST_ON);
    expect(detached, FM_ACTION_COMMITTED);
    assert(host_value.saves == saves + 1);
    assert(FM_ActionsBegin(value, &other) == FM_ACTION_ACCEPTED && other != open);
    assert(FM_ActionsPreview(open, selection(HOST_OFF)) == FM_ACTION_REJECTED);
    assert(FM_ActionsPreview(other, selection(HOST_OFF)) == FM_ACTION_ACCEPTED);

    host_value.defer_cancel = true;
    assert(FM_ActionsCancel(other) == FM_ACTION_RESTORING);
    assert(FM_ActionsCancel(other) == FM_ACTION_RESTORING);
    assert(!FM_ActionsCanTakeOver() && host_value.shown == HOST_OFF && restored == 0);
    assert(FM_ActionsBegin(value, &open) == FM_ACTION_REFUSED);
    host_restore();
    assert(FM_ActionsCanTakeOver() && restored == 1 && last_restore == FM_ACTION_RESTORED);
    assert(!FM_ActionsRestored(other, FM_ACTION_RESTORED));

    assert(FM_ActionsBegin(value, &open) == FM_ACTION_ACCEPTED);
    host_value.context_lost = true;
    assert(FM_ActionsCancel(open) == FM_ACTION_RESTORE_FAILED);
    assert(FM_ActionsCanTakeOver() && restored == 2 && last_restore == FM_ACTION_RESTORE_FAILED);
    host_value.context_lost = false;
    host_value.defer_cancel = false;

    assert(FM_ActionsBegin(value, &open) == FM_ACTION_ACCEPTED);
    const struct FM_ActionRequest failed = FM_ActionsCommit(open, selection(HOST_OFF));
    expect(failed, FM_ACTION_PENDING);
    host_finish(FM_ACTION_FAILED);
    expect(failed, FM_ACTION_FAILED);
    assert(FM_ActionsCanTakeOver() && host_value.committed == HOST_ON);
    host_value.defer = false;

    assert(FM_ActionsBegin(value, &open) == FM_ACTION_ACCEPTED);
    assert(FM_ActionsPreview(open, selection(HOST_OFF)) == FM_ACTION_ACCEPTED);
    host_value.context_lost = true;
    expect(FM_ActionsCommit(open, selection(HOST_OFF)), FM_ACTION_FAILED);
    assert(FM_ActionsCanTakeOver() && host_value.shown == HOST_ON);
    host_value.context_lost = false;
}

static void extensions(void)
{
    static struct HostExtension first = {.name = "look-one", .alias = "old-look", .stand_in = HOST_OFF};
    static struct HostExtension second = {.name = "look-two", .stand_in = HOST_ON};
    static struct HostExtension absent = {.name = "ignored"};
    static struct FM_ActionExtender one, two, unused;
    struct FM_ActionDescription desc;
    struct FM_ActionChoice option;
    FM_ActionSession session;
    one = host_extension(&first, "snapshot-value");
    two = host_extension(&second, "snapshot-value");
    unused = host_extension(&absent, "other-camera");
    assert(FM_ActionsExtend(&unused) && FM_ActionsExtend(&one) && FM_ActionsExtend(&two));
    assert(!FM_ActionsExtend(&one));
    assert(FM_ActionsDescribe(value, &desc) && desc.option_count == 4);
    assert(FM_ActionsOption(value, desc.revision, 2, &option) && option.extension);
    const FM_ActionKey first_key = option.key;
    assert(FM_ActionsOptionByName(value, desc.revision, "old-look", &option) && option.key == first_key);
    assert(FM_ActionsOption(value, desc.revision, 3, &option) && !strcmp(option.saved_name, "look-two"));
    assert(option.key != first_key && option.key > UINT32_MAX);
    assert(!FM_ActionsOptionByName(value, desc.revision, "ignored", &option));

    assert(FM_ActionsBegin(value, &session) == FM_ACTION_ACCEPTED);
    assert(FM_ActionsPreview(session, selection(first_key)) == FM_ACTION_ACCEPTED);
    assert(first.shown == 7 && host_value.stand_in == HOST_OFF && !first.active);
    assert(FM_ActionsCancel(session) == FM_ACTION_RESTORED);
    assert(!first.active);
    expect(FM_ActionsApply(value, selection(first_key)), FM_ACTION_COMMITTED);
    assert(first.applied == 1 && first.active);
    assert(FM_ActionsDescribe(value, &desc) && desc.current == first_key);

    host_value.refuse = true;
    assert(FM_ActionsApply(value, selection(HOST_ON)).admission == FM_ACTION_REFUSED);
    host_value.refuse = false;
    host_value.defer = true;
    const struct FM_ActionRequest failed = FM_ActionsApply(value, selection(HOST_ON));
    host_finish(FM_ACTION_FAILED);
    expect(failed, FM_ACTION_FAILED);
    assert(first.active && !first.cleared);
    host_value.defer = false;
    const unsigned int chosen = native_chosen;
    expect(FM_ActionsApply(value, selection(HOST_ON)), FM_ACTION_COMMITTED);
    assert(!first.active && first.cleared == 1 && native_chosen == chosen + 1);

    host_value.hide_extension = true;
    assert(FM_ActionsDescribe(value, &desc) && desc.option_count == 2);
    assert(!FM_ActionsOptionByKey(value, selection(first_key), &option));
    assert(FM_ActionsApply(value, selection(first_key)).admission == FM_ACTION_REJECTED);
    second.alias = "off";
    assert(FM_ActionsDescribe(value, &desc) && desc.option_count == 1 && desc.withheld_count == 2);
    assert(!FM_ActionsOptionByName(value, desc.revision, "off", &option));
    host_value.hide_extension = false;
    second.alias = "old-look";
    assert(FM_ActionsDescribe(value, &desc) && desc.option_count == 2 && desc.withheld_count == 2);
    assert(!FM_ActionsOptionByName(value, desc.revision, "old-look", &option));
}

int main(void)
{
    static const struct FM_ActionObserver observer = {
        .changed = on_changed, .completed = on_completed, .restored = on_restored,
        .native_chosen = on_native_chosen,
    };
    assert(FM_ActionsObserve(&observer) && !FM_ActionsObserve(&observer));
    identity_and_choices();
    apply_and_held();
    previews();
    extensions();
    const unsigned int before = changed;
    FM_ActionsChanged((struct FM_ActionRef){0});
    FM_ActionsChanged(value);
    assert(changed == before + 2);
    return 0;
}
