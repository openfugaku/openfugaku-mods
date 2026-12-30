#include "fixture.h"

#include <assert.h>
#include <string.h>

static const char target[] = "SETTINGS.JSN";
static const char staging[] = "SAVING.TMP";
static const struct FM_SafeFilesScope scope = {.target = target, .staging = staging};
static const struct FM_SafeFilesSource input = {.bytes = "new file", .size = 8};

static struct FM_SafeFiles *start(void)
{
    struct FM_SafeFiles *files = FM_CardioTestStart();
    FM_CardioTestSeed(1, target, "old file");
    FM_CardioTestSeed(2, target, "other SD card");
    return files;
}

static void expect_file(FM_SafeFilesMedium medium, const char *name, const char *contents)
{
    assert(FM_CardioTestMatches(medium, name, contents));
}

static void expect(struct FM_SafeFilesOutcome result, enum FM_SafeFilesStatus status,
                   enum FM_SafeFilesTarget contents, bool recover, bool reusable)
{
    assert(result.status == status);
    assert(result.target == contents);
    assert(result.recovery_required == recover);
    assert(result.staging_reusable == reusable);
}

static void absence_and_salvage(void)
{
    struct FM_SafeFiles *files = start();
    char bytes[32];
    size_t length;
    expect(FM_SafeFilesRead(files, &scope, 1, target, bytes, sizeof bytes, &length, false),
           FM_SAFE_FILES_OK, FM_SAFE_FILES_UNKNOWN, false, true);
    assert(length == 8 && memcmp(bytes, "old file", length) == 0);

    FM_CardioTestRecord(1, FM_CARDIO_TEST_RECORD_UNREADABLE);
    expect(FM_SafeFilesRead(files, &scope, 1, target, bytes, sizeof bytes, &length, true),
           FM_SAFE_FILES_STORAGE, FM_SAFE_FILES_UNKNOWN, true, false);
    assert(length == 0);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_STORAGE, FM_SAFE_FILES_UNKNOWN, true, false);
    assert(FM_CardioTestObserve(1).mutations == 0);

    FM_CardioTestRecord(1, FM_CARDIO_TEST_RECORD_UNUSABLE);
    expect(FM_SafeFilesRead(files, &scope, 1, target, bytes, sizeof bytes, &length, false),
           FM_SAFE_FILES_UNUSABLE_RECORD, FM_SAFE_FILES_UNKNOWN, false, false);
    assert(length == 0);
    expect(FM_SafeFilesRead(files, &scope, 1, target, bytes, sizeof bytes, &length, true),
           FM_SAFE_FILES_UNUSABLE_RECORD, FM_SAFE_FILES_UNKNOWN, false, false);
    assert(length == 8 && memcmp(bytes, "old file", length) == 0);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_UNUSABLE_RECORD, FM_SAFE_FILES_UNKNOWN, false, false);
    FM_CardioTestSeed(1, target, NULL);
    expect(FM_SafeFilesRead(files, &scope, 1, target, bytes, sizeof bytes, &length, true),
           FM_SAFE_FILES_UNUSABLE_RECORD, FM_SAFE_FILES_UNKNOWN, false, false);
    assert(length == 0);
    FM_CardioTestSeed(1, target, "old file");

    struct FM_SafeFilesSource repair = input;
    repair.repair_unusable_record = true;
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &repair),
           FM_SAFE_FILES_OK, FM_SAFE_FILES_VERIFIED_NEW, false, true);
    expect_file(1, target, "new file");
}

static void interrupted_replacement_drains_and_recovers(void)
{
    struct FM_SafeFiles *files = start();
    const struct FM_SafeFilesSealed handle = FM_CardioTestSeal("new file");
    const struct FM_SafeFilesSource sealed = {.sealed = &handle};
    FM_CardioTestFail(FM_CARDIO_TEST_INSTALL, FM_SAFE_FILES_STORAGE, true);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &sealed),
           FM_SAFE_FILES_STORAGE, FM_SAFE_FILES_UNKNOWN, true, false);
    expect_file(1, target, "new ");
    const struct FM_CardioTestStats stats = FM_CardioTestObserve(1);
    assert(stats.drains == 1 && !stats.in_flight && !stats.holds_scope && stats.holds_sealed);

    FM_CardioTestFail(FM_CARDIO_TEST_RETIRE, FM_SAFE_FILES_STORAGE, false);
    expect(FM_SafeFilesRecover(files, &scope, 1),
           FM_SAFE_FILES_STORAGE, FM_SAFE_FILES_VERIFIED_NEW, true, false);
    expect_file(1, target, "new file");
    assert(FM_CardioTestObserve(1).holds_sealed);
    const struct FM_SafeFilesSource different = {.bytes = "another file", .size = 12};
    FM_CardioTestFail(FM_CARDIO_TEST_RETIRE, FM_SAFE_FILES_STORAGE, false);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &different),
           FM_SAFE_FILES_STORAGE, FM_SAFE_FILES_UNKNOWN, true, false);
    expect_file(1, target, "new file");
    expect(FM_SafeFilesRecover(files, &scope, 1),
           FM_SAFE_FILES_OK, FM_SAFE_FILES_VERIFIED_NEW, false, true);
    assert(!FM_CardioTestObserve(1).holds_sealed && FM_CardioTestObserve(1).installations == 2);
}

static void medium_and_scope(void)
{
    struct FM_SafeFiles *files = start();
    expect(FM_SafeFilesReplace(files, &scope, 0, target, &input),
           FM_SAFE_FILES_NO_MEDIUM, FM_SAFE_FILES_UNKNOWN, true, false);
    FM_CardioTestRefuseWrites(true);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_WRITES_REFUSED, FM_SAFE_FILES_VERIFIED_OLD, false, true);
    FM_CardioTestRefuseWrites(false);
    FM_CardioTestFail(FM_CARDIO_TEST_STAGE, FM_SAFE_FILES_STORAGE, false);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_STORAGE, FM_SAFE_FILES_VERIFIED_OLD, true, false);
    expect_file(1, target, "old file");
    FM_CardioTestSwap(FM_CARDIO_TEST_INSTALL, 2);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_STALE_MEDIUM, FM_SAFE_FILES_UNKNOWN, true, false);
    expect(FM_SafeFilesRecover(files, &scope, 1),
           FM_SAFE_FILES_STALE_MEDIUM, FM_SAFE_FILES_UNKNOWN, true, false);
    const struct FM_CardioTestStats other = FM_CardioTestObserve(2);
    assert(other.drains == 1 && !other.in_flight && other.mutations == 0);
    expect_file(1, target, "old file");
    expect_file(2, target, "other SD card");

    FM_CardioTestSelect(1);
    FM_CardioTestRefuseWrites(true);
    expect(FM_SafeFilesRecover(files, &scope, 1),
           FM_SAFE_FILES_WRITES_REFUSED, FM_SAFE_FILES_VERIFIED_OLD, true, false);
    FM_CardioTestRefuseWrites(false);
    FM_CardioTestRecord(1, FM_CARDIO_TEST_RECORD_OUTSIDE_SCOPE);
    FM_CardioTestSeed(1, "OTHER.JSN", "keep this");
    expect(FM_SafeFilesRecover(files, &scope, 1),
           FM_SAFE_FILES_UNUSABLE_RECORD, FM_SAFE_FILES_UNKNOWN, false, false);
    expect(FM_SafeFilesReplace(files, &scope, 1, "OTHER.JSN", &input),
           FM_SAFE_FILES_INVALID_SCOPE, FM_SAFE_FILES_UNKNOWN, true, false);
    assert(FM_CardioTestObserve(1).mutations == 1);
    expect_file(1, "OTHER.JSN", "keep this");
}

static void qualified_methods(void)
{
    struct FM_SafeFiles *files = start();
    FM_CardioTestSetCapabilities(FM_SAFE_FILES_EXACT_PADDING, FM_SAFE_FILES_EXACT_WRITE);
    const struct FM_SafeFilesSource padded = {.bytes = "new", .size = 3, .allows_newline_padding = true};
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_UNSUPPORTED, FM_SAFE_FILES_UNKNOWN, false, false);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &padded),
           FM_SAFE_FILES_OK, FM_SAFE_FILES_VERIFIED_NEW, false, true);
    expect_file(1, target, "new\n\n\n\n\n");

    FM_CardioTestSetCapabilities(FM_SAFE_FILES_RENAME_OVER, 0);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &padded),
           FM_SAFE_FILES_OK, FM_SAFE_FILES_VERIFIED_NEW, false, true);
    expect_file(1, target, "new");
    FM_CardioTestSetCapabilities(0, FM_SAFE_FILES_DURABLE_TARGET);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_UNSUPPORTED, FM_SAFE_FILES_UNKNOWN, false, false);
}

static void interrupted_create_keeps_verified_absence(void)
{
    struct FM_SafeFiles *files = start();
    FM_CardioTestSeed(1, target, NULL);
    FM_CardioTestFail(FM_CARDIO_TEST_INSTALL, FM_SAFE_FILES_WRITES_REFUSED, false);
    expect(FM_SafeFilesReplace(files, &scope, 1, target, &input),
           FM_SAFE_FILES_WRITES_REFUSED, FM_SAFE_FILES_VERIFIED_OLD, true, false);
    expect_file(1, target, NULL);
    expect(FM_SafeFilesRecover(files, &scope, 1),
           FM_SAFE_FILES_OK, FM_SAFE_FILES_VERIFIED_NEW, false, true);
    expect_file(1, target, "new file");
}

int main(void)
{
    absence_and_salvage();
    interrupted_replacement_drains_and_recovers();
    medium_and_scope();
    qualified_methods();
    interrupted_create_keeps_verified_absence();
}
