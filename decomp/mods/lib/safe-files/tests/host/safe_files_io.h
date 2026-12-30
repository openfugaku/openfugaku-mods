#ifndef FM_SAFE_FILES_IO_H
#define FM_SAFE_FILES_IO_H

#include "fm_safe_files.h"

enum FM_SafeFilesCapability {
    FM_SAFE_FILES_DURABLE_STAGE = 1u << 0,
    FM_SAFE_FILES_DURABLE_TARGET = 1u << 1,
    FM_SAFE_FILES_RENAME_OVER = 1u << 2,
    FM_SAFE_FILES_EXACT_WRITE = 1u << 3,
    FM_SAFE_FILES_EXACT_PADDING = 1u << 4,
    FM_SAFE_FILES_TRUSTED_MISSING = 1u << 5,
    FM_SAFE_FILES_SAFE_RETIRE = 1u << 6,
    FM_SAFE_FILES_SENSES_SWAP = 1u << 7,
};

enum FM_SafeFilesMethod {
    FM_SAFE_FILES_RENAME,
    FM_SAFE_FILES_COPY,
    FM_SAFE_FILES_PADDED_COPY,
};

struct FM_SafeFilesStamp {
    bool present;
    size_t length;
    uint8_t digest[32];
};

struct FM_SafeFilesRecord {
    const char *target;
    enum FM_SafeFilesMethod method;
    struct FM_SafeFilesStamp old_target, new_target;
    bool superseded;
    struct FM_SafeFilesStamp superseding_target;
};

/* Each operation checks medium when it executes. begin holds the scope until
 * end drains accepted I/O. A record returned by inspect has a validated
 * durable source or a verified supersession receipt. stage takes ownership
 * of a sealed source if a record can depend on it and never changes the
 * target. CAPACITY or WRITES_REFUSED from stage leaves the staging name
 * reusable. WRITES_REFUSED from install leaves the target unchanged. install
 * keeps recovery evidence reachable until retire. stamp verifies target
 * durability as well as length and content. */
struct FM_SafeFilesIo {
    enum FM_SafeFilesStatus (*begin)(void *, const struct FM_SafeFilesScope *, FM_SafeFilesMedium);
    void (*end)(void *);
    unsigned int (*capabilities)(void *, FM_SafeFilesMedium);
    enum FM_SafeFilesStatus (*inspect)(void *, FM_SafeFilesMedium, struct FM_SafeFilesRecord *);
    enum FM_SafeFilesStatus (*stamp)(void *, FM_SafeFilesMedium, const char *target,
                                    struct FM_SafeFilesStamp *);
    enum FM_SafeFilesStatus (*stage)(void *, FM_SafeFilesMedium, const char *target,
                                    const struct FM_SafeFilesSource *,
                                    struct FM_SafeFilesRecord *);
    enum FM_SafeFilesStatus (*install)(void *, FM_SafeFilesMedium, const struct FM_SafeFilesRecord *);
    enum FM_SafeFilesStatus (*retire)(void *, FM_SafeFilesMedium);
    enum FM_SafeFilesStatus (*read)(void *, FM_SafeFilesMedium, const char *target,
                                   char *, size_t capacity, size_t *length);
};

struct FM_SafeFiles {
    const struct FM_SafeFilesIo *io;
    void *context;
};

#endif
