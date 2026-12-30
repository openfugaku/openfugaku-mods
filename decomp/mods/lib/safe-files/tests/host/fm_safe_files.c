#include "safe_files_io.h"

#include <string.h>

static struct FM_SafeFilesOutcome outcome(enum FM_SafeFilesStatus status)
{
    return (struct FM_SafeFilesOutcome){.status = status, .recovery_required = true};
}

static bool equal_stamp(const struct FM_SafeFilesStamp *a, const struct FM_SafeFilesStamp *b)
{
    return a->present == b->present &&
        (!a->present || (a->length == b->length && !memcmp(a->digest, b->digest, sizeof a->digest)));
}

static bool allows(unsigned int capabilities, enum FM_SafeFilesMethod method)
{
    const unsigned int durable = FM_SAFE_FILES_DURABLE_STAGE | FM_SAFE_FILES_DURABLE_TARGET |
        FM_SAFE_FILES_SAFE_RETIRE | FM_SAFE_FILES_SENSES_SWAP;
    unsigned int required = durable;
    switch (method) {
    case FM_SAFE_FILES_RENAME:
        required |= FM_SAFE_FILES_RENAME_OVER;
        break;
    case FM_SAFE_FILES_COPY:
        required |= FM_SAFE_FILES_TRUSTED_MISSING | FM_SAFE_FILES_EXACT_WRITE;
        break;
    case FM_SAFE_FILES_PADDED_COPY:
        required |= FM_SAFE_FILES_TRUSTED_MISSING | FM_SAFE_FILES_EXACT_PADDING;
        break;
    default:
        return false;
    }
    return (capabilities & required) == required;
}

static struct FM_SafeFilesOutcome retire(struct FM_SafeFiles *files, FM_SafeFilesMedium medium)
{
    struct FM_SafeFilesOutcome result = outcome(files->io->retire(files->context, medium));
    if (result.status != FM_SAFE_FILES_STALE_MEDIUM)
        result.target = FM_SAFE_FILES_VERIFIED_NEW;
    if (result.status == FM_SAFE_FILES_OK) {
        result.recovery_required = false;
        result.staging_reusable = true;
    }
    return result;
}

static struct FM_SafeFilesOutcome complete(struct FM_SafeFiles *files, FM_SafeFilesMedium medium,
                                            const struct FM_SafeFilesRecord *record)
{
    struct FM_SafeFilesStamp target;
    enum FM_SafeFilesStatus status = files->io->stamp(files->context, medium, record->target, &target);
    if (status != FM_SAFE_FILES_OK)
        return outcome(status);
    if (equal_stamp(&target, record->superseded ? &record->superseding_target : &record->new_target))
        return retire(files, medium);
    if (record->superseded)
        return outcome(FM_SAFE_FILES_STORAGE);
    if (!allows(files->io->capabilities(files->context, medium), record->method)) {
        struct FM_SafeFilesOutcome result = outcome(FM_SAFE_FILES_UNSUPPORTED);
        if (equal_stamp(&target, &record->old_target))
            result.target = FM_SAFE_FILES_VERIFIED_OLD;
        return result;
    }
    status = files->io->install(files->context, medium, record);
    if (status != FM_SAFE_FILES_OK) {
        struct FM_SafeFilesOutcome result = outcome(status);
        if (status == FM_SAFE_FILES_WRITES_REFUSED && equal_stamp(&target, &record->old_target))
            result.target = FM_SAFE_FILES_VERIFIED_OLD;
        return result;
    }
    status = files->io->stamp(files->context, medium, record->target, &target);
    if (status != FM_SAFE_FILES_OK)
        return outcome(status);
    if (!equal_stamp(&target, &record->new_target))
        return outcome(FM_SAFE_FILES_STORAGE);
    return retire(files, medium);
}

static struct FM_SafeFilesOutcome recover(struct FM_SafeFiles *files,
                                           const struct FM_SafeFilesScope *scope,
                                           FM_SafeFilesMedium medium)
{
    struct FM_SafeFilesRecord record;
    enum FM_SafeFilesStatus status = files->io->inspect(files->context, medium, &record);
    if (status == FM_SAFE_FILES_MISSING)
        return (struct FM_SafeFilesOutcome){.status = FM_SAFE_FILES_OK, .staging_reusable = true};
    if (status == FM_SAFE_FILES_UNUSABLE_RECORD ||
        (status == FM_SAFE_FILES_OK && !FM_SafeFilesScopeContains(scope, record.target)))
        return (struct FM_SafeFilesOutcome){.status = FM_SAFE_FILES_UNUSABLE_RECORD};
    if (status != FM_SAFE_FILES_OK)
        return outcome(status);
    return complete(files, medium, &record);
}

static enum FM_SafeFilesStatus begin(struct FM_SafeFiles *files,
                                     const struct FM_SafeFilesScope *scope, FM_SafeFilesMedium medium)
{
    if (!scope || !scope->staging || (!scope->target && !scope->contains))
        return FM_SAFE_FILES_INVALID_SCOPE;
    if (!medium)
        return FM_SAFE_FILES_NO_MEDIUM;
    return files->io->begin(files->context, scope, medium);
}

struct FM_SafeFilesOutcome FM_SafeFilesRecover(struct FM_SafeFiles *files,
    const struct FM_SafeFilesScope *scope, FM_SafeFilesMedium medium)
{
    enum FM_SafeFilesStatus status = begin(files, scope, medium);
    if (status != FM_SAFE_FILES_OK)
        return outcome(status);
    struct FM_SafeFilesOutcome result = recover(files, scope, medium);
    files->io->end(files->context);
    return result;
}

struct FM_SafeFilesOutcome FM_SafeFilesRead(struct FM_SafeFiles *files,
    const struct FM_SafeFilesScope *scope, FM_SafeFilesMedium medium, const char *target,
    char *bytes, size_t capacity, size_t *length, bool salvage)
{
    *length = 0;
    if (!FM_SafeFilesScopeContains(scope, target))
        return outcome(FM_SAFE_FILES_INVALID_SCOPE);
    enum FM_SafeFilesStatus status = begin(files, scope, medium);
    if (status != FM_SAFE_FILES_OK)
        return outcome(status);
    struct FM_SafeFilesOutcome result = recover(files, scope, medium);
    if (result.status == FM_SAFE_FILES_OK ||
        (salvage && result.status == FM_SAFE_FILES_UNUSABLE_RECORD)) {
        status = files->io->read(files->context, medium, target, bytes, capacity, length);
        if (status == FM_SAFE_FILES_STALE_MEDIUM)
            result = outcome(status);
        else if (status != FM_SAFE_FILES_OK &&
                 (status != FM_SAFE_FILES_MISSING || result.status == FM_SAFE_FILES_OK))
            result.status = status;
    }
    files->io->end(files->context);
    return result;
}

struct FM_SafeFilesOutcome FM_SafeFilesReplace(struct FM_SafeFiles *files,
    const struct FM_SafeFilesScope *scope, FM_SafeFilesMedium medium, const char *target,
    const struct FM_SafeFilesSource *source)
{
    if (!FM_SafeFilesScopeContains(scope, target))
        return outcome(FM_SAFE_FILES_INVALID_SCOPE);
    enum FM_SafeFilesStatus status = begin(files, scope, medium);
    if (status != FM_SAFE_FILES_OK)
        return outcome(status);

    struct FM_SafeFilesRecord record = {.target = target};
    struct FM_SafeFilesOutcome result = {.status = FM_SAFE_FILES_UNSUPPORTED};
    const unsigned int capabilities = files->io->capabilities(files->context, medium);
    if (allows(capabilities, FM_SAFE_FILES_RENAME))
        record.method = FM_SAFE_FILES_RENAME;
    else if (allows(capabilities, FM_SAFE_FILES_COPY))
        record.method = FM_SAFE_FILES_COPY;
    else if (source->allows_newline_padding && allows(capabilities, FM_SAFE_FILES_PADDED_COPY))
        record.method = FM_SAFE_FILES_PADDED_COPY;
    else
        goto done;

    result = recover(files, scope, medium);
    if (result.status == FM_SAFE_FILES_UNUSABLE_RECORD && source->repair_unusable_record) {
        status = files->io->retire(files->context, medium);
        if (status == FM_SAFE_FILES_OK)
            result = (struct FM_SafeFilesOutcome){.status = FM_SAFE_FILES_OK, .staging_reusable = true};
        else
            result = outcome(status);
    }
    if (result.status != FM_SAFE_FILES_OK) {
        result.target = FM_SAFE_FILES_UNKNOWN;
        goto done;
    }
    status = files->io->stamp(files->context, medium, target, &record.old_target);
    if (status != FM_SAFE_FILES_OK) {
        result = outcome(status);
        goto done;
    }
    status = files->io->stage(files->context, medium, target, source, &record);
    if (status != FM_SAFE_FILES_OK) {
        result = outcome(status);
        if (status != FM_SAFE_FILES_STALE_MEDIUM)
            result.target = FM_SAFE_FILES_VERIFIED_OLD;
        if (status == FM_SAFE_FILES_CAPACITY || status == FM_SAFE_FILES_WRITES_REFUSED)
            result = (struct FM_SafeFilesOutcome){
                .status = status, .target = FM_SAFE_FILES_VERIFIED_OLD, .staging_reusable = true,
            };
        goto done;
    }
    result = complete(files, medium, &record);
done:
    files->io->end(files->context);
    return result;
}
