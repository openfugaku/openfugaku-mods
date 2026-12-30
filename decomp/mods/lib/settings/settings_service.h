#ifndef FM_SETTINGS_SERVICE_H
#define FM_SETTINGS_SERVICE_H

#include "fm_json.h"
#include "fm_safe_files.h"
#include "fm_settings.h"

struct FM_SettingsWork {
    FM_SettingsMedium (*medium)(void *);
    void (*schedule)(void *);
    /* Queue the next bounded retry if the policy still has one available. */
    bool (*retry_read)(void *);
};

struct FM_SettingsOwnerState {
    const struct FM_SettingsSection *section;
    void *snapshot;
    struct FM_SettingsLoadStatus load;
    struct FM_SettingsTicketResult last_save;
    FM_SettingsRevision revision, requested, completed, failed;
    FM_SettingsRevision writing;
    FM_SettingsMedium edited_on, values_on, requested_on;
    enum FM_SettingsFailure write_failure;
    bool dirty, read, queued, requested_edit, repair, writing_now, writing_repair;
};

/* The build reserves everything before the service accepts work, including
 * one codec snapshot per owner and a candidate of the largest owner type.
 * Each instance serializes one declared document on the work context. */
struct FM_Settings {
    struct FM_SafeFiles *files;
    struct FM_SafeFilesScope scope;
    const struct FM_SettingsWork *work;
    void *work_context;
    struct FM_SettingsOwnerState *owners;
    size_t owner_count;
    struct FM_SettingsTicket *tickets;
    char *verified, *output, *rewrite, *patch;
    size_t capacity, verified_length;
    jsmntok_t *tokens;
    int token_count;
    void *candidate;
    size_t candidate_capacity;
    FM_SettingsMedium accepted_on, observed, read_on;
    bool salvaged, read_queued, working;
};

/* The provider's ready/startup, medium and work callbacks drive these. A
 * boot snapshot is published only for early-safe owners and only if its
 * recovery proof and medium binding still hold. */
bool FM_SettingsCheckDeclarations(const struct FM_Settings *);
void FM_SettingsReadAll(struct FM_Settings *);
void FM_SettingsBootSnapshot(struct FM_Settings *, FM_SettingsMedium, const char *,
                             size_t length, bool verified);
void FM_SettingsRun(struct FM_Settings *);

enum FM_SettingsFailure FM_SettingsRewriteSection(
    struct FM_Settings *, const char *source, size_t length, const char *path,
    const char *patch, size_t patch_length, char *out, size_t *written);
bool FM_SettingsParseDocument(struct FM_Settings *, struct x70_json *, const char *, size_t);
int FM_SettingsFindSection(const struct x70_json *, const char *path, const char **, size_t *);

#endif
