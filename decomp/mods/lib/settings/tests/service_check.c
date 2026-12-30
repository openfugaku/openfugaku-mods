#include "fixture.h"
#include "work_fixture.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char target[] = "SETTINGS.JSN";

struct Owner {
    int value;
    int merged_value;
    int *read_peer;
    int seen_peer;
    unsigned int publications, completions;
    enum FM_SettingsFailure encode_failure;
    bool resident, on_owner_context;
    FM_SettingsMedium swap_before_context;
};

struct Fixture {
    struct FM_Settings settings;
    struct Owner values[2];
    int snapshots[2], candidate;
    struct FM_SettingsSection sections[2];
    struct FM_SettingsOwnerState owners[2];
    char verified[256], output[256], rewrite[256], patch[256];
    jsmntok_t tokens[48];
};

static enum FM_SettingsFailure decode(void *context, const char *bytes, size_t length, void *out)
{
    (void)context;
    if (length != 1 || bytes[0] < '0' || bytes[0] > '9')
        return FM_SETTINGS_CODEC;
    *(int *)out = bytes[0] - '0';
    return FM_SETTINGS_SUCCESS;
}

static void apply(void *context, const void *candidate)
{
    struct Owner *owner = context;
    assert(owner->on_owner_context);
    owner->value = candidate ? *(const int *)candidate : -1;
}

static void capture(void *context, void *snapshot)
{
    *(int *)snapshot = ((struct Owner *)context)->value;
}

static void merge_pending(void *context, const void *candidate)
{
    struct Owner *owner = context;
    assert(owner->on_owner_context);
    owner->merged_value = *(const int *)candidate;
}

static bool matches(const void *context, const void *candidate)
{
    return ((const struct Owner *)context)->value == *(const int *)candidate;
}

static enum FM_SettingsFailure encode(void *context, const void *snapshot,
    const struct FM_SettingsSource *source, char *out, size_t capacity, size_t *length)
{
    struct Owner *owner = context;
    assert(source == NULL);
    if (owner->encode_failure)
        return owner->encode_failure;
    const int count = snprintf(out, capacity, "%d", *(const int *)snapshot);
    if (count < 0 || (size_t)count >= capacity)
        return FM_SETTINGS_CAPACITY;
    *length = (size_t)count;
    return FM_SETTINGS_SUCCESS;
}

static void publish(void *context)
{
    struct Owner *owner = context;
    assert(owner->on_owner_context);
    ++owner->publications;
    if (owner->read_peer)
        owner->seen_peer = *owner->read_peer;
}

static void ticket_completed(void *context, const struct FM_SettingsTicket *ticket)
{
    struct Owner *owner = context;
    assert(owner->on_owner_context);
    assert(FM_SettingsAskTicket(ticket).state != FM_SETTINGS_SAVE_PENDING);
    ++owner->completions;
}

static bool ready(const void *context)
{
    return ((const struct Owner *)context)->resident;
}

static void dispatch(void *context, void (*invoke)(void *), void *argument)
{
    struct Owner *owner = context;
    assert(!owner->on_owner_context);
    if (owner->swap_before_context) {
        FM_CardioTestSelect(owner->swap_before_context);
        owner->swap_before_context = 0;
    }
    owner->on_owner_context = true;
    invoke(argument);
    owner->on_owner_context = false;
}

static void init(struct Fixture *f)
{
    *f = (struct Fixture){0};
    f->settings = (struct FM_Settings){
        .files = FM_CardioTestStart(), .scope = {.target = target, .staging = "SAVING.TMP"},
        .owners = f->owners, .owner_count = 2,
        .verified = f->verified, .output = f->output, .rewrite = f->rewrite, .patch = f->patch,
        .capacity = sizeof f->verified, .tokens = f->tokens,
        .token_count = sizeof f->tokens / sizeof f->tokens[0],
        .candidate = &f->candidate, .candidate_capacity = sizeof f->candidate,
    };
    FM_WorkTestStart(&f->settings);
    for (size_t i = 0; i < 2; ++i) {
        f->values[i].resident = true;
        f->sections[i] = (struct FM_SettingsSection){
            .document = target, .path = i == 0 ? "parent.a" : "b", .owner = &f->values[i],
            .startup = i == 0 ? FM_SETTINGS_EARLY_SAFE : FM_SETTINGS_WHEN_READY,
            .ready = ready, .dispatch = dispatch,
            .candidate_size = sizeof(int), .apply = apply, .decode = decode, .capture = capture,
            .matches = matches, .encode = encode, .published = publish, .ticket_completed = ticket_completed,
        };
        f->owners[i] = (struct FM_SettingsOwnerState){.section = &f->sections[i], .snapshot = &f->snapshots[i]};
    }
    assert(FM_SettingsCheckDeclarations(&f->settings));
}

static void expect_file(FM_SettingsMedium medium, const char *contents)
{
    assert(FM_CardioTestMatches(medium, target, contents));
}

static void step(void)
{
    assert(FM_WorkTestStep());
}

static void load(struct Fixture *f)
{
    FM_SettingsReadAll(&f->settings);
    step();
}

static void refresh(struct Fixture *f, size_t owner)
{
    const struct FM_SettingsSection *const selection[] = {&f->sections[owner]};
    FM_SettingsRefresh(&f->settings, selection, 1);
    step();
}

static void edit(struct Fixture *f, size_t owner, int value)
{
    f->values[owner].value = value;
    FM_SettingsPublish(&f->settings, &f->sections[owner]);
}

static struct FM_SettingsLoadStatus status(struct Fixture *f, size_t owner)
{
    return FM_SettingsLoadStatus(&f->settings, &f->sections[owner]);
}

static void save(struct Fixture *f, size_t owner, struct FM_SettingsTicket *ticket)
{
    FM_SettingsRequestSave(&f->settings, &f->sections[owner], ticket);
}

static void check_ticket(const struct FM_SettingsTicket *ticket, enum FM_SettingsTicketState state,
                         enum FM_SettingsFailure failure, int line)
{
    const struct FM_SettingsTicketResult result = FM_SettingsAskTicket(ticket);
    if (result.state != state || result.failure != failure)
        fprintf(stderr, "line %d: ticket state %d, failure %d, expected %d, %d\n",
                line, result.state, result.failure, state, failure);
    assert(result.state == state && result.failure == failure);
}

#define expect_ticket(ticket, state, failure) check_ticket(ticket, state, failure, __LINE__)

static void declarations_and_pending_reads(void)
{
    struct Fixture f;
    init(&f);
    f.sections[1].path = "parent";
    assert(!FM_SettingsCheckDeclarations(&f.settings));
    f.sections[1].path = "b";
    const char input[] = "{\"parent\":{\"a\":1},\"b\":2}";
    FM_CardioTestSeed(1, target, input);

    FM_SettingsReadAll(&f.settings);
    edit(&f, 0, 7);
    FM_SettingsBootSnapshot(&f.settings, 1, input, strlen(input), false);
    assert(!status(&f, 0).first_attempt_finished && f.values[0].value == 7);
    FM_SettingsBootSnapshot(&f.settings, 1, input, strlen(input), true);
    assert(status(&f, 0).first_attempt_finished && f.values[0].value == 7);
    assert(!status(&f, 1).first_attempt_finished && f.values[1].publications == 0);
    step();
    assert(f.values[0].value == 7 && !status(&f, 0).values_from_medium);
    assert(f.values[1].value == 2 && status(&f, 1).values_from_medium);

    FM_CardioTestSeed(1, target, "{\"parent\":{\"a\":3},\"b\":4}");
    refresh(&f, 0);
    assert(f.values[0].value == 7 && f.values[1].value == 2);
    load(&f);
    assert(f.values[0].value == 7 && f.values[1].value == 4);
    assert(f.values[0].publications == 1);

    f.sections[0].merge_pending = merge_pending;
    refresh(&f, 0);
    assert(f.values[0].value == 7 && f.values[0].merged_value == 3 && f.values[0].publications == 2);
}

static void only_verified_early_sections_load_at_boot(void)
{
    struct Fixture f;
    init(&f);
    const char input[] = "{\"parent\":{\"a\":1},\"b\":2}";
    FM_SettingsBootSnapshot(&f.settings, 1, input, strlen(input), false);
    assert(f.values[0].value == -1 && !status(&f, 0).first_attempt_finished);
    assert(f.values[1].publications == 0);
    FM_SettingsBootSnapshot(&f.settings, 1, input, strlen(input), true);
    assert(f.values[0].value == 1 && status(&f, 0).values_from_medium);
    assert(f.values[1].publications == 0);
    FM_CardioTestSeed(1, target, input);
    f.values[1].resident = false;
    load(&f);
    assert(f.values[1].publications == 0 && !status(&f, 1).first_attempt_finished);
    f.values[1].resident = true;
    refresh(&f, 1);
    assert(f.values[1].value == 2 && status(&f, 1).first_attempt_finished);
    FM_CardioTestSelect(2);
    FM_SettingsBootSnapshot(&f.settings, 1, input, strlen(input), true);
    assert(f.values[0].value == -1 && !status(&f, 0).values_from_medium);
}

static void raw_preservation_and_owner_failure(void)
{
    struct Fixture f;
    init(&f);
    FM_CardioTestSeed(1, target, "{ \"unknown\": [ 0 , \"\\u0061\" ], \"parent\" : {\"raw\": true , \"a\" : 1}, \"b\" : \"rejected\" }\n");
    load(&f);
    assert(status(&f, 1).state == FM_SETTINGS_LOAD_INVALID);
    struct FM_SettingsTicket a = {0}, b = {0}, unchanged = {0};
    edit(&f, 0, 5);
    save(&f, 0, &a);
    save(&f, 1, &unchanged);
    step();
    expect_ticket(&a, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_ticket(&unchanged, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_CODEC);
    expect_file(1, "{ \"unknown\": [ 0 , \"\\u0061\" ], \"parent\" : {\"raw\": true , \"a\" : 5}, \"b\" : \"rejected\" }\n");

    edit(&f, 1, 6);
    f.values[1].encode_failure = FM_SETTINGS_CAPACITY;
    FM_SettingsReleaseTicket(&f.settings, &a);
    edit(&f, 0, 7);
    save(&f, 0, &a);
    save(&f, 1, &b);
    step();
    expect_ticket(&a, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_ticket(&b, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_CAPACITY);
    expect_file(1, "{ \"unknown\": [ 0 , \"\\u0061\" ], \"parent\" : {\"raw\": true , \"a\" : 7}, \"b\" : \"rejected\" }\n");

    FM_CardioTestSeed(1, target, "{ \"unknown\": 3 , \"parent\" : {\"raw\": false , \"a\" : 8}, \"b\" : \"rejected\" }");
    refresh(&f, 0);
    f.values[1].encode_failure = FM_SETTINGS_SUCCESS;
    struct FM_SettingsTicket again = {0};
    save(&f, 1, &again);
    step();
    expect_ticket(&again, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_ticket(&b, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_file(1, "{ \"unknown\": 3 , \"parent\" : {\"raw\": false , \"a\" : 8}, \"b\" : 6 }");
}

static void snapshots_tickets_and_work_gate(void)
{
    struct Fixture f;
    init(&f);
    struct FM_SettingsTicket first = {0}, second = {0}, retry = {0};
    edit(&f, 0, 1);
    save(&f, 0, &first);
    edit(&f, 0, 2);
    save(&f, 0, &second);
    edit(&f, 0, 3);
    FM_WorkTestPause(true);
    assert(FM_SettingsSavePending(&f.settings));
    assert(!FM_WorkTestStep());
    expect_ticket(&first, FM_SETTINGS_SAVE_PENDING, FM_SETTINGS_SUCCESS);
    FM_WorkTestPause(false);
    step();
    assert(!FM_SettingsSavePending(&f.settings) && FM_CardioTestObserve(1).installations == 1);
    expect_ticket(&first, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_ticket(&second, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    assert(first.result.requested < first.result.saved && first.result.saved == second.result.requested);
    assert(f.values[0].value == 3 && f.values[0].completions == 2);
    expect_file(1, "{\"parent\":{\"a\":2}}");

    FM_SettingsReleaseTicket(&f.settings, &second);
    FM_CardioTestRefuseWrites(true);
    save(&f, 0, &second);
    step();
    expect_ticket(&second, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_WRITES_REFUSED);
    FM_CardioTestRefuseWrites(false);
    save(&f, 0, &retry);
    step();
    expect_ticket(&second, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_ticket(&retry, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_file(1, "{\"parent\":{\"a\":3}}");
}

static void medium_and_retries(void)
{
    struct Fixture f;
    init(&f);
    struct FM_SettingsTicket absent = {0}, stale = {0}, saved = {0};
    FM_CardioTestSelect(0);
    save(&f, 0, &absent);
    expect_ticket(&absent, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_NO_MEDIUM);
    FM_SettingsReadAll(&f.settings);
    FM_CardioTestSelect(1);
    step();
    assert(status(&f, 0).failure == FM_SETTINGS_NO_MEDIUM);
    assert(f.values[0].publications == 0);

    FM_CardioTestSeed(1, target, "{\"parent\":{\"a\":1}}");
    FM_WorkTestRetries(1);
    FM_CardioTestFail(FM_CARDIO_TEST_INSPECT, FM_SAFE_FILES_STORAGE, false);
    load(&f);
    assert(status(&f, 0).retries_pending && status(&f, 0).first_attempt_finished);
    step();
    assert(status(&f, 0).state == FM_SETTINGS_LOAD_APPLIED && !status(&f, 0).retries_pending);
    assert(f.values[0].value == 1);

    edit(&f, 0, 3);
    save(&f, 0, &stale);
    FM_CardioTestSelect(2);
    step();
    expect_ticket(&stale, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_STALE_MEDIUM);
    expect_file(1, "{\"parent\":{\"a\":1}}");
    FM_CardioTestSelect(1);
    edit(&f, 0, 4);
    save(&f, 0, &saved);
    step();
    expect_ticket(&saved, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    expect_ticket(&stale, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_STALE_MEDIUM);
    expect_ticket(&absent, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_NO_MEDIUM);

    FM_CardioTestSeed(1, target, "{\"parent\":{\"a\":8}}");
    FM_CardioTestSwap(FM_CARDIO_TEST_END, 2);
    load(&f);
    assert(status(&f, 0).failure == FM_SETTINGS_STALE_MEDIUM);
    assert(f.values[0].value == 4);
    FM_CardioTestRecord(2, FM_CARDIO_TEST_RECORD_UNREADABLE);
    load(&f);
    assert(status(&f, 0).state == FM_SETTINGS_LOAD_STORAGE && !status(&f, 0).values_from_medium);
    assert(f.values[0].value == -1);
}

static void checks_medium_on_the_owner_context(void)
{
    struct Fixture f;
    init(&f);
    FM_CardioTestSeed(1, target, "{\"parent\":{\"a\":1},\"b\":2}");
    f.values[0].swap_before_context = 2;
    load(&f);
    assert(status(&f, 0).failure == FM_SETTINGS_STALE_MEDIUM);
    assert(f.values[0].publications == 0 && f.values[1].publications == 0);
}

static void guarded_updates_and_salvage(void)
{
    struct Fixture f;
    init(&f);
    FM_CardioTestSeed(1, target, "{\"parent\":{\"a\":1},\"b\":2}");
    load(&f);
    int candidates[2];
    struct FM_SettingsUpdate updates[2] = {
        {.section = &f.sections[0], .candidate = &candidates[0], .candidate_capacity = sizeof(int)},
        {.section = &f.sections[1], .candidate = &candidates[1], .candidate_capacity = sizeof(int)},
    };
    assert(FM_SettingsPrepareUpdate(&f.settings, &updates[0], "1", 1) == FM_SETTINGS_SUCCESS);
    assert(!updates[0].changed);
    assert(FM_SettingsPrepareUpdate(&f.settings, &updates[0], "?", 1) == FM_SETTINGS_CODEC);
    assert(FM_SettingsCommitUpdates(&f.settings, updates, 1) == FM_SETTINGS_CODEC);
    assert(FM_SettingsPrepareUpdate(&f.settings, &updates[0], "1", 1) == FM_SETTINGS_SUCCESS);
    assert(FM_SettingsPrepareUpdate(&f.settings, &updates[1], "4", 1) == FM_SETTINGS_SUCCESS);
    edit(&f, 0, 1);
    assert(FM_SettingsCommitUpdates(&f.settings, updates, 2) == FM_SETTINGS_STALE_REVISION);
    assert(f.values[1].value == 2 && !FM_SettingsSavePending(&f.settings));

    assert(FM_SettingsPrepareUpdate(&f.settings, &updates[0], "3", 1) == FM_SETTINGS_SUCCESS);
    FM_CardioTestSelect(2);
    assert(FM_SettingsCommitUpdates(&f.settings, updates, 2) == FM_SETTINGS_STALE_MEDIUM);
    FM_CardioTestSelect(1);
    f.values[0].read_peer = &f.values[1].value;
    assert(FM_SettingsCommitUpdates(&f.settings, updates, 2) == FM_SETTINGS_SUCCESS);
    assert(f.values[0].value == 3 && f.values[1].value == 4 && f.values[0].seen_peer == 4);
    step();

    FM_CardioTestRecord(1, FM_CARDIO_TEST_RECORD_UNUSABLE);
    load(&f);
    assert(status(&f, 0).state == FM_SETTINGS_LOAD_SALVAGED);
    struct FM_SettingsTicket normal = {0}, repair = {0};
    edit(&f, 0, 6);
    save(&f, 0, &normal);
    step();
    expect_ticket(&normal, FM_SETTINGS_SAVE_FAILED, FM_SETTINGS_CODEC);
    FM_SettingsRequestRepair(&f.settings, &f.sections[0], &repair);
    step();
    expect_ticket(&repair, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    assert(!FM_CardioTestObserve(1).has_record);
    expect_file(1, "{\"parent\":{\"a\":6},\"b\":4}");
}

static enum FM_SettingsFailure document_decode(void *context, const char *bytes, size_t length, void *out)
{
    assert(length == 7 && bytes[0] == '{' && bytes[6] == '}');
    return decode(context, bytes + 5, 1, out);
}

static enum FM_SettingsFailure document_encode(void *context, const void *snapshot,
    const struct FM_SettingsSource *source, char *out, size_t capacity, size_t *length)
{
    (void)context;
    assert(source && source->medium == 1 && source->length == 7);
    assert(memcmp(source->bytes, "{\"n\":4}", source->length) == 0);
    const int count = snprintf(out, capacity, "{\"n\":%d}", *(const int *)snapshot);
    if (count < 0 || (size_t)count >= capacity)
        return FM_SETTINGS_CAPACITY;
    *length = (size_t)count;
    return FM_SETTINGS_SUCCESS;
}

static void expect_source(void *context, const struct FM_SettingsSource *source)
{
    const char *expected = context;
    assert(source->medium == 1 && source->length == strlen(expected));
    assert(memcmp(source->bytes, expected, source->length) == 0);
}

static void whole_document_source_is_scoped(void)
{
    struct Fixture f;
    init(&f);
    f.settings.owner_count = 1;
    f.sections[0].path = "";
    f.sections[0].decode = document_decode;
    f.sections[0].encode = document_encode;
    assert(FM_SettingsCheckDeclarations(&f.settings));
    FM_CardioTestSeed(1, target, "{\"n\":1}");
    load(&f);
    assert(f.values[0].value == 1);
    assert(FM_SettingsVisitSource(&f.settings, &f.sections[0], expect_source, "{\"n\":1}"));
    assert(!FM_SettingsVisitSource(&f.settings, &f.sections[1], expect_source, NULL));

    FM_CardioTestSeed(1, target, "{\"n\":4}");
    struct FM_SettingsTicket ticket = {0};
    edit(&f, 0, 8);
    save(&f, 0, &ticket);
    step();
    expect_ticket(&ticket, FM_SETTINGS_SAVE_SAVED, FM_SETTINGS_SUCCESS);
    assert(FM_SettingsVisitSource(&f.settings, &f.sections[0], expect_source, "{\"n\":8}"));
    FM_CardioTestSelect(2);
    assert(!FM_SettingsVisitSource(&f.settings, &f.sections[0], expect_source, NULL));
}

int main(void)
{
    declarations_and_pending_reads();
    only_verified_early_sections_load_at_boot();
    raw_preservation_and_owner_failure();
    snapshots_tickets_and_work_gate();
    medium_and_retries();
    checks_medium_on_the_owner_context();
    guarded_updates_and_salvage();
    whole_document_source_is_scoped();
}
