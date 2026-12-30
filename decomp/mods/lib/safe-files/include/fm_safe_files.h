#ifndef FM_SAFE_FILES_H
#define FM_SAFE_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct FM_SafeFiles;

/* Zero means cardio has not identified a medium. A binding is captured when
 * work is requested and remains fixed through execution and publication. */
typedef uint64_t FM_SafeFilesMedium;

struct FM_SafeFilesScope {
    const char *staging;
    const char *target; /* Fixed target, or NULL for a scope with several targets. */
    bool (*contains)(const char *target, void *context);
    void *context;
};

static inline bool FM_SafeFilesScopeContains(const struct FM_SafeFilesScope *scope,
                                             const char *target)
{
    if (!scope || !scope->staging || !target || !strcmp(scope->staging, target))
        return false;
    return scope->target ? !strcmp(scope->target, target) :
        scope->contains && scope->contains(target, scope->context);
}

enum FM_SafeFilesStatus {
    FM_SAFE_FILES_OK,
    FM_SAFE_FILES_MISSING,
    FM_SAFE_FILES_NO_MEDIUM,
    FM_SAFE_FILES_STALE_MEDIUM,
    FM_SAFE_FILES_WRITES_REFUSED,
    FM_SAFE_FILES_UNSUPPORTED,
    FM_SAFE_FILES_CAPACITY,
    FM_SAFE_FILES_STORAGE,
    FM_SAFE_FILES_INVALID_SCOPE,
    FM_SAFE_FILES_UNUSABLE_RECORD,
};

enum FM_SafeFilesTarget {
    FM_SAFE_FILES_UNKNOWN,
    FM_SAFE_FILES_VERIFIED_OLD, /* Includes verified absence. */
    FM_SAFE_FILES_VERIFIED_NEW,
};

struct FM_SafeFilesOutcome {
    enum FM_SafeFilesStatus status;
    enum FM_SafeFilesTarget target;
    bool recovery_required;
    bool staging_reusable;
};

/* Cardio supplies the sealed source and keeps it available until safe-files
 * returns it after verification and retirement of the replacement record. */
struct FM_SafeFilesSealed {
    uintptr_t handle;
};

struct FM_SafeFilesSource {
    const char *bytes;
    size_t size;
    const struct FM_SafeFilesSealed *sealed; /* If present, use its staged bytes. */
    bool allows_newline_padding;
    bool repair_unusable_record;
};

/* Run on a work task. The scope is serialized through each operation and
 * its I/O is drained before return. At execution, every recovery/mutation
 * uses medium and returns STALE_MEDIUM for a swap. */
struct FM_SafeFilesOutcome FM_SafeFilesRecover(
    struct FM_SafeFiles *, const struct FM_SafeFilesScope *, FM_SafeFilesMedium);
struct FM_SafeFilesOutcome FM_SafeFilesReplace(
    struct FM_SafeFiles *, const struct FM_SafeFilesScope *, FM_SafeFilesMedium,
    const char *target, const struct FM_SafeFilesSource *);

/* Recover the scope and read under the same guard. The target answer describes
 * the interrupted replacement found in the scope, if any. With salvage enabled,
 * UNUSABLE_RECORD can return bytes from an unverified target only after
 * recovery has ruled out a usable record. The caller reports them as salvaged.
 * If no target bytes can be read, an unusable record still prevents trusting
 * target absence. The caller checks the medium before publishing bytes. */
struct FM_SafeFilesOutcome FM_SafeFilesRead(
    struct FM_SafeFiles *, const struct FM_SafeFilesScope *, FM_SafeFilesMedium,
    const char *target, char *bytes, size_t capacity, size_t *length, bool salvage);

#endif
