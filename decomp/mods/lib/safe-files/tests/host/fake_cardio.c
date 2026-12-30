#include "fixture.h"

#include <assert.h>
#include <string.h>

enum { CAPACITY = 512, FILE_COUNT = 3 };

struct FM_FakeCardioFile {
    char bytes[CAPACITY];
    size_t length;
    bool present;
};

struct FM_FakeCardioMedium {
    struct FM_FakeCardioFile file[FILE_COUNT];
    struct FM_FakeCardioFile staging;
    struct FM_SafeFilesRecord record;
    const char *staging_name;
    bool unreadable, unusable, sealed_owned;
    unsigned int mutations, installations;
};

struct FM_FakeCardio {
    struct FM_FakeCardioMedium media[2];
    struct FM_FakeCardioFile sealed;
    struct FM_SafeFiles files;
    const struct FM_SafeFilesScope *scope;
    FM_SafeFilesMedium medium;
    unsigned int capabilities;
    bool writes_refused, in_flight;
    unsigned int drains;
    enum FM_CardioTestPoint swap_point;
    FM_SafeFilesMedium swap_to;
    bool swap_pending;
    enum FM_CardioTestPoint fault_point;
    enum FM_SafeFilesStatus fault;
    bool partial_install;
};

static struct FM_FakeCardio fixture;

static struct FM_FakeCardioMedium *medium_state(struct FM_FakeCardio *fake, FM_SafeFilesMedium medium)
{
    assert(medium && medium <= 2);
    return &fake->media[medium - 1];
}

static struct FM_FakeCardioFile *find_file(struct FM_FakeCardio *fake, FM_SafeFilesMedium medium,
                                          const char *name)
{
    static const char *const names[] = {"SETTINGS.JSN", "AF.JSN", "OTHER.JSN"};
    for (size_t i = 0; i < FILE_COUNT; ++i)
        if (!strcmp(names[i], name))
            return &medium_state(fake, medium)->file[i];
    return NULL;
}

static void set_file(struct FM_FakeCardio *fake, FM_SafeFilesMedium medium, const char *name,
                     const char *contents)
{
    struct FM_FakeCardioFile *file = find_file(fake, medium, name);
    assert(file);
    *file = (struct FM_FakeCardioFile){0};
    if (contents) {
        file->length = strlen(contents);
        assert(file->length < sizeof file->bytes);
        memcpy(file->bytes, contents, file->length + 1);
        file->present = true;
    }
}

static enum FM_SafeFilesStatus check(struct FM_FakeCardio *fake, FM_SafeFilesMedium medium,
                                    enum FM_CardioTestPoint point, bool writes)
{
    if (fake->swap_pending && point == fake->swap_point) {
        fake->medium = fake->swap_to;
        fake->swap_pending = false;
    }
    if (medium != fake->medium)
        return FM_SAFE_FILES_STALE_MEDIUM;
    if (writes && fake->writes_refused)
        return FM_SAFE_FILES_WRITES_REFUSED;
    if (fake->fault && point == fake->fault_point) {
        enum FM_SafeFilesStatus status = fake->fault;
        fake->fault = FM_SAFE_FILES_OK;
        return status;
    }
    return FM_SAFE_FILES_OK;
}

static enum FM_SafeFilesStatus begin(void *ptr, const struct FM_SafeFilesScope *scope,
                                    FM_SafeFilesMedium medium)
{
    struct FM_FakeCardio *fake = ptr;
    assert(!fake->scope);
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_BEGIN, false);
    if (!status)
        fake->scope = scope;
    return status;
}

static void end(void *ptr)
{
    struct FM_FakeCardio *fake = ptr;
    assert(fake->scope);
    check(fake, fake->medium, FM_CARDIO_TEST_END, false);
    if (fake->in_flight) {
        fake->in_flight = false;
        ++fake->drains;
    }
    fake->scope = NULL;
}

static unsigned int capabilities(void *ptr, FM_SafeFilesMedium medium)
{
    struct FM_FakeCardio *fake = ptr;
    (void)medium;
    return fake->capabilities;
}

static struct FM_SafeFilesStamp fingerprint(const struct FM_FakeCardioFile *file)
{
    struct FM_SafeFilesStamp result = {.present = file->present, .length = file->length};
    /* Deterministic content identity for fixture bytes only. */
    uint32_t key = UINT32_C(2166136261);
    for (size_t i = 0; i < file->length; ++i)
        key = (key ^ (uint8_t)file->bytes[i]) * UINT32_C(16777619);
    memcpy(result.digest, &key, sizeof key);
    return result;
}

static enum FM_SafeFilesStatus inspect(void *ptr, FM_SafeFilesMedium medium,
                                      struct FM_SafeFilesRecord *record)
{
    struct FM_FakeCardio *fake = ptr;
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_INSPECT, false);
    if (status)
        return status;
    const struct FM_FakeCardioMedium *sd = medium_state(fake, medium);
    if (sd->unreadable)
        return FM_SAFE_FILES_STORAGE;
    if (!sd->staging_name || strcmp(sd->staging_name, fake->scope->staging))
        return FM_SAFE_FILES_MISSING;
    if (sd->unusable)
        return FM_SAFE_FILES_UNUSABLE_RECORD;
    *record = sd->record;
    return FM_SAFE_FILES_OK;
}

static enum FM_SafeFilesStatus stamp(void *ptr, FM_SafeFilesMedium medium,
                                    const char *target, struct FM_SafeFilesStamp *out)
{
    struct FM_FakeCardio *fake = ptr;
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_STAMP, false);
    if (status)
        return status;
    struct FM_FakeCardioFile *file = find_file(fake, medium, target);
    if (!file)
        return FM_SAFE_FILES_STORAGE;
    *out = fingerprint(file);
    return FM_SAFE_FILES_OK;
}

static enum FM_SafeFilesStatus stage(void *ptr, FM_SafeFilesMedium medium, const char *target,
    const struct FM_SafeFilesSource *source, struct FM_SafeFilesRecord *record)
{
    struct FM_FakeCardio *fake = ptr;
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_STAGE, true);
    if (status)
        return status;
    struct FM_FakeCardioMedium *sd = medium_state(fake, medium);
    assert(!sd->staging_name);
    if (source->sealed && (source->sealed->handle != 1 || !fake->sealed.present))
        return FM_SAFE_FILES_STORAGE;
    const size_t length = source->sealed ? fake->sealed.length : source->size;
    if (length >= sizeof sd->staging.bytes)
        return FM_SAFE_FILES_CAPACITY;
    sd->staging = (struct FM_FakeCardioFile){.present = true, .length = length};
    memcpy(sd->staging.bytes, source->sealed ? fake->sealed.bytes : source->bytes, length);
    if (record->method == FM_SAFE_FILES_PADDED_COPY && record->old_target.length > length) {
        memset(sd->staging.bytes + length, '\n', record->old_target.length - length);
        sd->staging.length = record->old_target.length;
    }
    record->target = target;
    record->new_target = fingerprint(&sd->staging);
    sd->record = *record;
    sd->staging_name = fake->scope->staging;
    sd->sealed_owned = source->sealed != NULL;
    ++sd->mutations;
    return FM_SAFE_FILES_OK;
}

static enum FM_SafeFilesStatus install(void *ptr, FM_SafeFilesMedium medium,
                                      const struct FM_SafeFilesRecord *record)
{
    struct FM_FakeCardio *fake = ptr;
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_INSTALL, true);
    if (status == FM_SAFE_FILES_STALE_MEDIUM)
        fake->in_flight = true;
    if (status == FM_SAFE_FILES_OK ||
        (status == FM_SAFE_FILES_STORAGE && fake->partial_install)) {
        struct FM_FakeCardioMedium *sd = medium_state(fake, medium);
        struct FM_FakeCardioFile *file = find_file(fake, medium, record->target);
        assert(file);
        *file = sd->staging;
        if (status) {
            file->length /= 2;
            fake->in_flight = true;
        }
        ++sd->mutations;
        ++sd->installations;
    }
    return status;
}

static enum FM_SafeFilesStatus retire(void *ptr, FM_SafeFilesMedium medium)
{
    struct FM_FakeCardio *fake = ptr;
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_RETIRE, true);
    if (!status) {
        struct FM_FakeCardioMedium *sd = medium_state(fake, medium);
        sd->staging_name = NULL;
        sd->unusable = sd->sealed_owned = false;
        ++sd->mutations;
    }
    return status;
}

static enum FM_SafeFilesStatus read_file(void *ptr, FM_SafeFilesMedium medium, const char *target,
                                        char *out, size_t capacity, size_t *length)
{
    struct FM_FakeCardio *fake = ptr;
    enum FM_SafeFilesStatus status = check(fake, medium, FM_CARDIO_TEST_READ, false);
    if (status)
        return status;
    const struct FM_FakeCardioFile *file = find_file(fake, medium, target);
    if (!file || !file->present)
        return FM_SAFE_FILES_MISSING;
    if (file->length > capacity)
        return FM_SAFE_FILES_CAPACITY;
    memcpy(out, file->bytes, file->length);
    *length = file->length;
    return FM_SAFE_FILES_OK;
}

struct FM_SafeFiles *FM_CardioTestStart(void)
{
    static const struct FM_SafeFilesIo io = {
        begin, end, capabilities, inspect, stamp, stage, install, retire, read_file,
    };
    fixture = (struct FM_FakeCardio){
        .files = {&io, &fixture}, .medium = 1,
        .capabilities = FM_SAFE_FILES_DURABLE_STAGE | FM_SAFE_FILES_DURABLE_TARGET |
            FM_SAFE_FILES_EXACT_WRITE | FM_SAFE_FILES_TRUSTED_MISSING |
            FM_SAFE_FILES_SAFE_RETIRE | FM_SAFE_FILES_SENSES_SWAP,
    };
    return &fixture.files;
}

FM_SafeFilesMedium FM_CardioTestMedium(void)
{
    return fixture.medium;
}

void FM_CardioTestSelect(FM_SafeFilesMedium medium)
{
    fixture.medium = medium;
}

void FM_CardioTestSeed(FM_SafeFilesMedium medium, const char *target, const char *contents)
{
    set_file(&fixture, medium, target, contents);
}

bool FM_CardioTestMatches(FM_SafeFilesMedium medium, const char *target, const char *contents)
{
    const struct FM_FakeCardioFile *file = find_file(&fixture, medium, target);
    assert(file);
    if (!contents)
        return !file->present;
    return file->present && file->length == strlen(contents) &&
        memcmp(file->bytes, contents, file->length) == 0;
}

struct FM_SafeFilesSealed FM_CardioTestSeal(const char *contents)
{
    const size_t length = strlen(contents);
    assert(length < CAPACITY);
    fixture.sealed = (struct FM_FakeCardioFile){.length = length, .present = true};
    memcpy(fixture.sealed.bytes, contents, length);
    return (struct FM_SafeFilesSealed){.handle = 1};
}

void FM_CardioTestRecord(FM_SafeFilesMedium medium, enum FM_CardioTestRecord record)
{
    struct FM_FakeCardioMedium *sd = medium_state(&fixture, medium);
    sd->unreadable = record == FM_CARDIO_TEST_RECORD_UNREADABLE;
    sd->unusable = record == FM_CARDIO_TEST_RECORD_UNUSABLE;
    if (sd->unusable)
        sd->staging_name = "SAVING.TMP";
    if (record == FM_CARDIO_TEST_RECORD_OUTSIDE_SCOPE) {
        assert(sd->staging_name);
        sd->record.target = "OTHER.JSN";
    }
}

void FM_CardioTestSetCapabilities(unsigned int enable, unsigned int disable)
{
    fixture.capabilities = (fixture.capabilities & ~disable) | enable;
}

void FM_CardioTestRefuseWrites(bool refuse)
{
    fixture.writes_refused = refuse;
}

void FM_CardioTestFail(enum FM_CardioTestPoint point, enum FM_SafeFilesStatus status, bool partial)
{
    fixture.fault_point = point;
    fixture.fault = status;
    fixture.partial_install = partial;
}

void FM_CardioTestSwap(enum FM_CardioTestPoint point, FM_SafeFilesMedium medium)
{
    fixture.swap_pending = true;
    fixture.swap_point = point;
    fixture.swap_to = medium;
}

struct FM_CardioTestStats FM_CardioTestObserve(FM_SafeFilesMedium medium)
{
    const struct FM_FakeCardioMedium *sd = medium_state(&fixture, medium);
    return (struct FM_CardioTestStats){
        .mutations = sd->mutations, .installations = sd->installations, .drains = fixture.drains,
        .has_record = sd->staging_name != NULL, .holds_sealed = sd->sealed_owned,
        .in_flight = fixture.in_flight, .holds_scope = fixture.scope != NULL,
    };
}
