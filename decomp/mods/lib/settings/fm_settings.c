#include "settings_service.h"
#include "settings_ticket.h"

#include <limits.h>
#include <string.h>

static struct FM_SettingsOwnerState *owner_state(const struct FM_Settings *settings,
                                                 const struct FM_SettingsSection *section)
{
    for (size_t i = 0; i < settings->owner_count; ++i)
        if (settings->owners[i].section == section)
            return &settings->owners[i];
    return NULL;
}

bool FM_SettingsCheckDeclarations(const struct FM_Settings *settings)
{
    if (!settings->scope.target || !settings->owner_count || settings->capacity < 3 ||
        settings->capacity > INT_MAX)
        return false;
    for (size_t i = 0; i < settings->owner_count; ++i) {
        const struct FM_SettingsOwnerState *owner = &settings->owners[i];
        const struct FM_SettingsSection *section = owner->section;
        if (!section || !section->document || !section->path ||
            strcmp(section->document, settings->scope.target) || !owner->snapshot ||
            !section->decode || !section->apply || !section->capture || !section->encode ||
            section->candidate_size > settings->candidate_capacity)
            return false;
        const char *path = section->path;
        const size_t length = strlen(path);
        if ((!length && settings->owner_count != 1) || length >= 128 ||
            (length && (path[0] == '.' || path[length - 1] == '.' || strstr(path, ".."))))
            return false;
        for (size_t j = 0; j < i; ++j) {
            const char *peer = settings->owners[j].section->path;
            const size_t other = strlen(peer);
            const size_t shared = length < other ? length : other;
            if (!strncmp(path, peer, shared) &&
                (!path[shared] || !peer[shared]) &&
                ((!path[shared] && !peer[shared]) || path[shared] == '.' || peer[shared] == '.'))
                return false;
        }
    }
    return true;
}

static enum FM_SettingsFailure failure_from(enum FM_SafeFilesStatus status)
{
    switch (status) {
    case FM_SAFE_FILES_OK:
    case FM_SAFE_FILES_MISSING: return FM_SETTINGS_SUCCESS;
    case FM_SAFE_FILES_NO_MEDIUM: return FM_SETTINGS_NO_MEDIUM;
    case FM_SAFE_FILES_STALE_MEDIUM: return FM_SETTINGS_STALE_MEDIUM;
    case FM_SAFE_FILES_UNSUPPORTED:
    case FM_SAFE_FILES_WRITES_REFUSED: return FM_SETTINGS_WRITES_REFUSED;
    case FM_SAFE_FILES_CAPACITY: return FM_SETTINGS_CAPACITY;
    default: return FM_SETTINGS_STORAGE;
    }
}

static FM_SettingsMedium medium(const struct FM_Settings *settings)
{
    return settings->work->medium(settings->work_context);
}

static void dispatch(const struct FM_SettingsSection *section, void (*invoke)(void *), void *argument)
{
    if (section->dispatch)
        section->dispatch(section->owner, invoke, argument);
    else
        invoke(argument);
}

static void publish_owner(void *argument)
{
    const struct FM_SettingsSection *section = *(const struct FM_SettingsSection **)argument;
    if (section->published)
        section->published(section->owner);
}

static void notify(const struct FM_SettingsSection *section)
{
    if (section->published)
        dispatch(section, publish_owner, &section);
}

struct TicketCompletion {
    const struct FM_SettingsSection *section;
    const struct FM_SettingsTicket *ticket;
};

static void completed_ticket(void *argument)
{
    const struct TicketCompletion *completion = argument;
    completion->section->ticket_completed(completion->section->owner, completion->ticket);
}

static void settle_tickets(struct FM_Settings *settings, struct FM_SettingsOwnerState *owner,
                           FM_SettingsMedium on, FM_SettingsRevision revision,
                           enum FM_SettingsFailure failure)
{
    const struct FM_SettingsTicketResult result = {
        .state = failure ? FM_SETTINGS_SAVE_FAILED : FM_SETTINGS_SAVE_SAVED,
        .failure = failure, .medium = on, .requested = revision,
        .saved = failure ? 0 : revision,
    };
    owner->last_save = result;
    if (failure)
        owner->failed = revision;
    else
        owner->completed = revision;
    for (struct FM_SettingsTicket *ticket = settings->tickets; ticket;) {
        struct FM_SettingsTicket *next = ticket->next;
        if (ticket->owner == owner->section &&
            FM_SettingsTicketCovered(&ticket->result, on, revision, failure)) {
            const FM_SettingsRevision requested = ticket->result.requested;
            ticket->result = result;
            ticket->result.requested = requested;
            if (owner->section->ticket_completed) {
                struct TicketCompletion completion = {owner->section, ticket};
                dispatch(owner->section, completed_ticket, &completion);
            }
        }
        ticket = next;
    }
}

static FM_SettingsMedium observe(struct FM_Settings *settings)
{
    const FM_SettingsMedium now = medium(settings);
    if (settings->observed == now)
        return now;
    settings->observed = now;
    settings->accepted_on = 0;
    settings->salvaged = false;
    for (size_t i = 0; i < settings->owner_count; ++i) {
        struct FM_SettingsOwnerState *owner = &settings->owners[i];
        owner->load = (struct FM_SettingsLoadStatus){0};
        if (owner->dirty && owner->edited_on != now)
            owner->dirty = false;
        if (owner->queued && owner->requested_on != now) {
            owner->queued = false;
            owner->repair = false;
            settle_tickets(settings, owner, owner->requested_on, owner->requested,
                           FM_SETTINGS_STALE_MEDIUM);
        }
    }
    return now;
}

struct FM_SettingsLoadStatus FM_SettingsLoadStatus(const struct FM_Settings *settings,
                                                   const struct FM_SettingsSection *section)
{
    const struct FM_SettingsOwnerState *owner = owner_state(settings, section);
    if (!owner || settings->observed != medium(settings))
        return (struct FM_SettingsLoadStatus){0};
    return owner->load;
}

static void edited(struct FM_SettingsOwnerState *owner, FM_SettingsMedium on)
{
    ++owner->revision;
    owner->dirty = true;
    owner->edited_on = on;
    owner->load.values_from_medium = false;
}

void FM_SettingsPublish(struct FM_Settings *settings, const struct FM_SettingsSection *section)
{
    const FM_SettingsMedium on = observe(settings);
    struct FM_SettingsOwnerState *owner = owner_state(settings, section);
    edited(owner, on);
    notify(section);
}

static void queue_save(struct FM_Settings *settings, struct FM_SettingsOwnerState *owner,
                        FM_SettingsMedium on, bool repair)
{
    owner->section->capture(owner->section->owner, owner->snapshot);
    owner->requested = owner->revision;
    owner->requested_on = on;
    owner->requested_edit = owner->dirty;
    owner->queued = true;
    owner->repair |= repair;
    settings->work->schedule(settings->work_context);
}

static void request(struct FM_Settings *settings, const struct FM_SettingsSection *section,
                     struct FM_SettingsTicket *ticket, bool repair)
{
    const FM_SettingsMedium on = observe(settings);
    struct FM_SettingsOwnerState *owner = owner_state(settings, section);
    ticket->owner = section;
    ticket->next = settings->tickets;
    settings->tickets = ticket;
    ticket->result = (struct FM_SettingsTicketResult){.medium = on, .requested = owner->revision};
    if (on) {
        queue_save(settings, owner, on, repair && settings->salvaged && settings->accepted_on == on);
    } else {
        settle_tickets(settings, owner, on, owner->revision, FM_SETTINGS_NO_MEDIUM);
    }
}

void FM_SettingsRequestSave(struct FM_Settings *settings, const struct FM_SettingsSection *section,
                            struct FM_SettingsTicket *ticket)
{
    request(settings, section, ticket, false);
}

void FM_SettingsRequestRepair(struct FM_Settings *settings, const struct FM_SettingsSection *section,
                              struct FM_SettingsTicket *ticket)
{
    request(settings, section, ticket, true);
}

struct FM_SettingsTicketResult FM_SettingsAskTicket(const struct FM_SettingsTicket *ticket)
{
    return ticket->result;
}

void FM_SettingsReleaseTicket(struct FM_Settings *settings, struct FM_SettingsTicket *ticket)
{
    for (struct FM_SettingsTicket **next = &settings->tickets; *next; next = &(*next)->next) {
        if (*next == ticket) {
            *next = ticket->next;
            *ticket = (struct FM_SettingsTicket){0};
            return;
        }
    }
}

bool FM_SettingsSavePending(const struct FM_Settings *settings)
{
    for (size_t i = 0; i < settings->owner_count; ++i)
        if (settings->owners[i].queued || settings->owners[i].writing_now)
            return true;
    return false;
}

static void start_read(struct FM_Settings *settings, FM_SettingsMedium on)
{
    if (settings->read_queued && settings->read_on != on) {
        for (size_t i = 0; i < settings->owner_count; ++i)
            settings->owners[i].read = false;
    }
    settings->read_on = on;
    settings->read_queued = true;
    settings->work->schedule(settings->work_context);
}

void FM_SettingsReadAll(struct FM_Settings *settings)
{
    start_read(settings, observe(settings));
    for (size_t i = 0; i < settings->owner_count; ++i)
        settings->owners[i].read = true;
}

void FM_SettingsRefresh(struct FM_Settings *settings,
                        const struct FM_SettingsSection *const owners[], size_t count)
{
    if (!count)
        return;
    start_read(settings, observe(settings));
    for (size_t i = 0; i < count; ++i)
        owner_state(settings, owners[i])->read = true;
}

/* Only this routine adds a source to the document cache. Failed reads leave
 * the last verified same-medium source available for diagnostics. */
static enum FM_SettingsFailure read_source(struct FM_Settings *settings, FM_SettingsMedium on,
                                           bool *missing)
{
    struct x70_json json;
    size_t length;
    *missing = false;
    struct FM_SafeFilesOutcome result = FM_SafeFilesRead(settings->files, &settings->scope, on,
        settings->scope.target, settings->patch, settings->capacity, &length, true);
    if (on && on != medium(settings))
        return FM_SETTINGS_STALE_MEDIUM;
    const bool salvage = result.status == FM_SAFE_FILES_UNUSABLE_RECORD;
    if (result.status == FM_SAFE_FILES_MISSING) {
        memcpy(settings->patch, "{}", 2);
        length = 2;
        *missing = true;
    } else if (!salvage && result.status != FM_SAFE_FILES_OK) {
        return failure_from(result.status);
    }
    if (!FM_SettingsParseDocument(settings, &json, settings->patch, length))
        return json.count == JSMN_ERROR_NOMEM ? FM_SETTINGS_CAPACITY : FM_SETTINGS_CODEC;
    memcpy(settings->verified, settings->patch, length);
    settings->verified_length = length;
    settings->accepted_on = on;
    settings->salvaged = salvage;
    return FM_SETTINGS_SUCCESS;
}

struct ReadPublication {
    struct FM_Settings *settings;
    struct FM_SettingsOwnerState *owner;
    FM_SettingsMedium medium;
    const void *candidate;
    bool stale;
};

static void apply_read(void *argument)
{
    struct ReadPublication *read = argument;
    struct FM_SettingsOwnerState *owner = read->owner;
    const struct FM_SettingsSection *section = owner->section;
    if (read->medium != medium(read->settings)) {
        read->stale = true;
        return;
    }
    if (owner->dirty && owner->edited_on == read->medium) {
        owner->load.values_from_medium = false;
        if (read->candidate && section->merge_pending) {
            section->merge_pending(section->owner, read->candidate);
            ++owner->revision;
            publish_owner(&section);
        }
        return;
    }
    section->apply(section->owner, read->candidate);
    ++owner->revision;
    owner->values_on = read->medium;
    owner->load.values_from_medium = read->candidate != NULL;
    publish_owner(&section);
}

static void publish_read(struct FM_Settings *settings, FM_SettingsMedium on,
                         enum FM_SettingsFailure failure, bool missing, bool retry, bool boot)
{
    for (size_t i = 0; i < settings->owner_count; ++i) {
        struct FM_SettingsOwnerState *owner = &settings->owners[i];
        const struct FM_SettingsSection *section = owner->section;
        if (boot ? section->startup != FM_SETTINGS_EARLY_SAFE : !owner->read)
            continue;
        if (!boot && !retry)
            owner->read = false;
        if (!boot && section->ready && !section->ready(section->owner))
            continue;
        const bool same_medium = owner->values_on == on && on;
        struct FM_SettingsLoadStatus status = {
            .first_attempt_finished = !boot || !failure,
            .failure = failure, .values_from_medium = same_medium && owner->load.values_from_medium,
            .retries_pending = retry,
        };
        const char *bytes = NULL;
        size_t length = 0;
        const void *candidate = NULL;
        if (failure) {
            status.state = failure == FM_SETTINGS_CODEC ? FM_SETTINGS_LOAD_INVALID : FM_SETTINGS_LOAD_STORAGE;
        } else if (missing) {
            status.state = FM_SETTINGS_LOAD_DOCUMENT_MISSING;
        } else {
            struct x70_json json;
            const int present = FM_SettingsParseDocument(settings, &json, settings->verified,
                    settings->verified_length) ?
                FM_SettingsFindSection(&json, section->path, &bytes, &length) : -1;
            if (!present) {
                status.state = FM_SETTINGS_LOAD_SECTION_MISSING;
            } else if (present < 0 || section->decode(section->owner, bytes, length, settings->candidate)) {
                status.state = FM_SETTINGS_LOAD_INVALID;
                status.failure = FM_SETTINGS_CODEC;
            } else {
                candidate = settings->candidate;
                status.state = settings->salvaged ? FM_SETTINGS_LOAD_SALVAGED : FM_SETTINGS_LOAD_APPLIED;
            }
        }
        if (failure != FM_SETTINGS_NO_MEDIUM && on != medium(settings)) {
            status = (struct FM_SettingsLoadStatus){.state = FM_SETTINGS_LOAD_STORAGE,
                .failure = FM_SETTINGS_STALE_MEDIUM, .first_attempt_finished = !boot};
        }
        owner->load = status;
        if (status.failure != FM_SETTINGS_STALE_MEDIUM && (!status.failure || !same_medium)) {
            struct ReadPublication read = {.settings = settings, .owner = owner,
                                          .medium = on, .candidate = candidate};
            dispatch(section, apply_read, &read);
            if (read.stale && status.failure != FM_SETTINGS_NO_MEDIUM) {
                observe(settings);
                owner->load = (struct FM_SettingsLoadStatus){.state = FM_SETTINGS_LOAD_STORAGE,
                    .failure = FM_SETTINGS_STALE_MEDIUM, .first_attempt_finished = !boot};
            }
        }
    }
}

void FM_SettingsBootSnapshot(struct FM_Settings *settings, FM_SettingsMedium on,
                             const char *bytes, size_t length, bool verified)
{
    struct x70_json json;
    const FM_SettingsMedium now = observe(settings);
    if (on && on == now && verified && length <= settings->capacity &&
        FM_SettingsParseDocument(settings, &json, bytes, length)) {
        memcpy(settings->verified, bytes, length);
        settings->verified_length = length;
        settings->accepted_on = on;
        settings->salvaged = false;
        publish_read(settings, on, FM_SETTINGS_SUCCESS, false, false, true);
    } else {
        publish_read(settings, now, FM_SETTINGS_CODEC, false, false, true);
    }
}

static void save(struct FM_Settings *settings, FM_SettingsMedium on)
{
    bool repair = false;
    for (size_t i = 0; i < settings->owner_count; ++i) {
        struct FM_SettingsOwnerState *owner = &settings->owners[i];
        if (!owner->queued || owner->requested_on != on)
            continue;
        owner->writing_now = true;
        owner->writing = owner->requested;
        owner->write_failure = owner->load.state == FM_SETTINGS_LOAD_INVALID && !owner->requested_edit ?
            FM_SETTINGS_CODEC : FM_SETTINGS_SUCCESS;
        owner->writing_repair = owner->repair;
        owner->queued = owner->repair = false;
        repair |= owner->writing_repair;
    }
    bool missing;
    enum FM_SettingsFailure failure = read_source(settings, on, &missing);
    if (!failure && settings->salvaged && !repair)
        failure = FM_SETTINGS_CODEC;
    char *out = settings->output, *next = settings->rewrite;
    size_t length = settings->verified_length;
    const struct FM_SettingsSource source = {settings->verified, length, on};
    bool changed = false;
    if (!failure) {
        memcpy(out, source.bytes, length);
        for (size_t i = 0; i < settings->owner_count; ++i) {
            struct FM_SettingsOwnerState *owner = &settings->owners[i];
            if (!owner->writing_now || owner->write_failure)
                continue;
            const struct FM_SettingsSection *section = owner->section;
            size_t patch_length, written;
            owner->write_failure = section->encode(section->owner, owner->snapshot,
                *section->path ? NULL : &source, settings->patch, settings->capacity, &patch_length);
            if (!owner->write_failure)
                owner->write_failure = FM_SettingsRewriteSection(settings, out, length, section->path,
                                            settings->patch, patch_length, next, &written);
            if (!owner->write_failure) {
                char *previous = out;
                out = next;
                next = previous;
                length = written;
                changed = true;
            }
        }
    }
    if (on != medium(settings))
        failure = FM_SETTINGS_STALE_MEDIUM;
    if (changed && !failure) {
        const struct FM_SafeFilesSource output = {
            .bytes = out, .size = length, .allows_newline_padding = true,
            .repair_unusable_record = repair,
        };
        const struct FM_SafeFilesOutcome result = FM_SafeFilesReplace(
            settings->files, &settings->scope, on, settings->scope.target, &output);
        failure = failure_from(result.status);
        if (!failure && result.target != FM_SAFE_FILES_VERIFIED_NEW)
            failure = FM_SETTINGS_STORAGE;
        if (!failure) {
            /* Verify the accepted document including any exact-write padding. */
            settings->accepted_on = 0;
            const enum FM_SettingsFailure read_failure = read_source(settings, on, &missing);
            if (read_failure == FM_SETTINGS_STALE_MEDIUM)
                failure = read_failure;
        }
    }
    for (size_t i = 0; i < settings->owner_count; ++i) {
        struct FM_SettingsOwnerState *owner = &settings->owners[i];
        if (!owner->writing_now)
            continue;
        const enum FM_SettingsFailure final =
            failure == FM_SETTINGS_STALE_MEDIUM || !owner->write_failure ? failure : owner->write_failure;
        owner->writing_now = false;
        if (!final && owner->edited_on == on && owner->revision <= owner->writing)
            owner->dirty = false;
        settle_tickets(settings, owner, on, owner->writing, final);
    }
}

void FM_SettingsRun(struct FM_Settings *settings)
{
    if (settings->working)
        return;
    settings->working = true;
    const FM_SettingsMedium on = observe(settings);
    if (settings->read_queued) {
        bool missing = false;
        const FM_SettingsMedium requested = settings->read_on;
        enum FM_SettingsFailure failure = !requested ? FM_SETTINGS_NO_MEDIUM :
            requested != on ? FM_SETTINGS_STALE_MEDIUM : read_source(settings, requested, &missing);
        if (requested && requested != observe(settings))
            failure = FM_SETTINGS_STALE_MEDIUM;
        const bool retry = failure == FM_SETTINGS_STORAGE && settings->work->retry_read &&
            settings->work->retry_read(settings->work_context);
        settings->read_queued = retry;
        publish_read(settings, requested, failure, missing, retry, false);
    } else if (on && FM_SettingsSavePending(settings)) {
        save(settings, on);
    }
    settings->working = false;
    if (settings->read_queued || FM_SettingsSavePending(settings))
        settings->work->schedule(settings->work_context);
}

enum FM_SettingsFailure FM_SettingsPrepareUpdate(const struct FM_Settings *settings,
    struct FM_SettingsUpdate *update, const char *bytes, size_t length)
{
    const struct FM_SettingsSection *section = update->section;
    const struct FM_SettingsOwnerState *owner = owner_state(settings, section);
    const FM_SettingsMedium on = medium(settings);
    update->medium = 0;
    update->changed = false;
    if (!on)
        return FM_SETTINGS_NO_MEDIUM;
    if (!owner || !section->matches || update->candidate_capacity < section->candidate_size)
        return FM_SETTINGS_CAPACITY;
    const FM_SettingsRevision revision = owner->revision;
    enum FM_SettingsFailure result = section->decode(section->owner, bytes, length, update->candidate);
    if (on != medium(settings))
        return FM_SETTINGS_STALE_MEDIUM;
    if (!result) {
        update->medium = on;
        update->revision = revision;
        update->changed = !section->matches(section->owner, update->candidate);
    }
    return result;
}

static void apply_candidate(void *argument)
{
    const struct FM_SettingsUpdate *update = *(const struct FM_SettingsUpdate **)argument;
    update->section->apply(update->section->owner, update->candidate);
}

enum FM_SettingsFailure FM_SettingsCommitUpdates(struct FM_Settings *settings,
    const struct FM_SettingsUpdate updates[], size_t count)
{
    const FM_SettingsMedium on = observe(settings);
    for (size_t i = 0; i < count; ++i) {
        const struct FM_SettingsUpdate *update = &updates[i];
        const struct FM_SettingsOwnerState *owner = owner_state(settings, update->section);
        if (!update->medium)
            return FM_SETTINGS_CODEC;
        if (!on || update->medium != on)
            return FM_SETTINGS_STALE_MEDIUM;
        if (!owner || update->revision != owner->revision)
            return FM_SETTINGS_STALE_REVISION;
        for (size_t j = 0; j < i; ++j)
            if (updates[j].section == update->section)
                return FM_SETTINGS_CODEC;
    }
    for (size_t i = 0; i < count; ++i) {
        const struct FM_SettingsUpdate *update = &updates[i];
        if (update->changed) {
            dispatch(update->section, apply_candidate, &update);
            edited(owner_state(settings, update->section), on);
        }
    }
    for (size_t i = 0; i < count; ++i)
        if (updates[i].changed)
            queue_save(settings, owner_state(settings, updates[i].section), on, false);
    for (size_t i = 0; i < count; ++i)
        if (updates[i].changed)
            notify(updates[i].section);
    return FM_SETTINGS_SUCCESS;
}

void FM_SettingsVisit(const struct FM_Settings *settings,
                     void (*visit)(void *, const struct FM_SettingsDiagnostic *), void *context)
{
    for (size_t i = 0; i < settings->owner_count; ++i) {
        const struct FM_SettingsOwnerState *owner = &settings->owners[i];
        struct FM_SettingsDiagnostic diagnostic = {
            .section = owner->section, .revision = owner->revision, .requested = owner->requested,
            .completed = owner->completed, .failed = owner->failed, .save = owner->last_save,
            .load = FM_SettingsLoadStatus(settings, owner->section),
        };
        if (owner->section->diagnose)
            owner->section->diagnose(owner->section->owner, &diagnostic.owner);
        if (diagnostic.owner.length > sizeof diagnostic.owner.sample)
            diagnostic.owner.length = sizeof diagnostic.owner.sample;
        visit(context, &diagnostic);
    }
}

bool FM_SettingsVisitSource(const struct FM_Settings *settings, const struct FM_SettingsSection *section,
                           void (*visit)(void *, const struct FM_SettingsSource *), void *context)
{
    if (*section->path || !owner_state(settings, section) || !settings->accepted_on ||
        settings->accepted_on != medium(settings))
        return false;
    const struct FM_SettingsSource source = {
        settings->verified, settings->verified_length, settings->accepted_on,
    };
    visit(context, &source);
    return true;
}
