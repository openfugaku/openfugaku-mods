#ifndef FM_SETTINGS_H
#define FM_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct FM_Settings;
struct FM_SettingsSection;

typedef uint64_t FM_SettingsRevision;
typedef uint64_t FM_SettingsMedium;

enum FM_SettingsFailure {
    FM_SETTINGS_SUCCESS,
    FM_SETTINGS_STORAGE,
    FM_SETTINGS_CAPACITY,
    FM_SETTINGS_CODEC,
    FM_SETTINGS_NO_MEDIUM,
    FM_SETTINGS_STALE_MEDIUM,
    FM_SETTINGS_WRITES_REFUSED,
    FM_SETTINGS_STALE_REVISION,
};

enum FM_SettingsLoadState {
    FM_SETTINGS_LOAD_WAITING,
    FM_SETTINGS_LOAD_APPLIED,
    FM_SETTINGS_LOAD_DOCUMENT_MISSING,
    FM_SETTINGS_LOAD_SECTION_MISSING,
    FM_SETTINGS_LOAD_INVALID,
    FM_SETTINGS_LOAD_SALVAGED,
    FM_SETTINGS_LOAD_STORAGE,
};

struct FM_SettingsLoadStatus {
    enum FM_SettingsLoadState state;
    enum FM_SettingsFailure failure;
    bool first_attempt_finished;
    bool values_from_medium;
    bool retries_pending;
};

enum FM_SettingsTicketState {
    FM_SETTINGS_SAVE_PENDING,
    FM_SETTINGS_SAVE_SAVED,
    FM_SETTINGS_SAVE_FAILED,
};

struct FM_SettingsTicketResult {
    enum FM_SettingsTicketState state;
    enum FM_SettingsFailure failure;
    FM_SettingsMedium medium;
    FM_SettingsRevision requested;
    FM_SettingsRevision saved;
};

/* Caller supplies a zero-initialized ticket and holds it until release.
 * Fields belong to the service. Use FM_SettingsAskTicket to read it. */
struct FM_SettingsTicket {
    struct FM_SettingsTicketResult result;
    struct FM_SettingsTicket *next;
    const struct FM_SettingsSection *owner;
};

struct FM_SettingsSource {
    const char *bytes;
    size_t length;
    FM_SettingsMedium medium;
};

enum FM_SettingsStartup {
    FM_SETTINGS_WHEN_READY,
    FM_SETTINGS_EARLY_SAFE,
};

enum FM_SettingsSampleSource {
    FM_SETTINGS_SAMPLE_NONE,
    FM_SETTINGS_SAMPLE_INPUT,
    FM_SETTINGS_SAMPLE_OUTPUT,
};

struct FM_SettingsOwnerDiagnostic {
    const char *field;
    enum FM_SettingsSampleSource source;
    size_t length;
    char sample[64];
};

/* Build declarations assign one owner to each leaf or subtree of a named
 * document. An empty path is reserved for a single whole-document owner.
 * The codec owns its state and bounded candidate representation. Decode
 * validates into candidate storage. Apply publishes the candidate or the
 * defaults when it is NULL, in the owner's declared context. Capture copies
 * committed state to reserved storage when the owner requests a save. The
 * source is supplied to whole-document owners only. */
struct FM_SettingsSection {
    const char *document;
    const char *path;
    void *owner;
    enum FM_SettingsStartup startup;
    /* The provider refreshes the section when its owner becomes ready. */
    bool (*ready)(const void *owner);
    /* Run on the declared owner context and drain before returning. Omit if
     * the provider calls the service in the required owner context. */
    void (*dispatch)(void *owner, void (*invoke)(void *), void *argument);
    size_t candidate_size;
    enum FM_SettingsFailure (*decode)(void *owner, const char *bytes,
                                      size_t length, void *candidate);
    void (*apply)(void *owner, const void *candidate);
    void (*capture)(void *owner, void *snapshot);
    bool (*matches)(const void *owner, const void *candidate);
    enum FM_SettingsFailure (*encode)(void *owner, const void *snapshot, const struct FM_SettingsSource *,
                                      char *out, size_t capacity, size_t *length);
    /* Optional owner policy for a read with pending local edits. */
    void (*merge_pending)(void *owner, const void *candidate);
    void (*published)(void *owner);
    void (*ticket_completed)(void *owner, const struct FM_SettingsTicket *);
    void (*diagnose)(const void *owner, struct FM_SettingsOwnerDiagnostic *);
};

struct FM_SettingsLoadStatus FM_SettingsLoadStatus(
    const struct FM_Settings *, const struct FM_SettingsSection *);
/* Call after each committed owner edit, including edits that also request a
 * save. This advances its revision and notifies publication observers. */
void FM_SettingsPublish(struct FM_Settings *, const struct FM_SettingsSection *);
void FM_SettingsRequestSave(
    struct FM_Settings *, const struct FM_SettingsSection *, struct FM_SettingsTicket *);
/* Explicit repair is available after a salvaged load. */
void FM_SettingsRequestRepair(
    struct FM_Settings *, const struct FM_SettingsSection *, struct FM_SettingsTicket *);
struct FM_SettingsTicketResult FM_SettingsAskTicket(const struct FM_SettingsTicket *);
void FM_SettingsReleaseTicket(struct FM_Settings *, struct FM_SettingsTicket *);
bool FM_SettingsSavePending(const struct FM_Settings *);

/* Refresh reads one document and updates its verified source. It publishes
 * only the named owners and retains each owner's pending edits. */
void FM_SettingsRefresh(struct FM_Settings *,
                        const struct FM_SettingsSection *const owners[], size_t count);

struct FM_SettingsUpdate {
    const struct FM_SettingsSection *section;
    void *candidate;
    size_t candidate_capacity;
    FM_SettingsMedium medium;
    FM_SettingsRevision revision;
    bool changed;
};

/* The caller owns candidates and presents their typed differences. Commit
 * checks every candidate (including unchanged ones) before applying anything
 * and queues saves for changed owners. Include QR approvals in the same update. */
enum FM_SettingsFailure FM_SettingsPrepareUpdate(
    const struct FM_Settings *, struct FM_SettingsUpdate *, const char *bytes, size_t length);
enum FM_SettingsFailure FM_SettingsCommitUpdates(
    struct FM_Settings *, const struct FM_SettingsUpdate updates[], size_t count);

struct FM_SettingsDiagnostic {
    const struct FM_SettingsSection *section;
    FM_SettingsRevision revision, requested, completed, failed;
    struct FM_SettingsLoadStatus load;
    struct FM_SettingsTicketResult save;
    struct FM_SettingsOwnerDiagnostic owner;
};

/* Visits bounded, read-only owner state. Whole-document source bytes are held
 * for the callback and may be used only for the bound medium. */
void FM_SettingsVisit(const struct FM_Settings *,
                      void (*visit)(void *, const struct FM_SettingsDiagnostic *), void *);
bool FM_SettingsVisitSource(const struct FM_Settings *, const struct FM_SettingsSection *,
                            void (*visit)(void *, const struct FM_SettingsSource *), void *);

/* x70_settings_play_window (x70_settings.h) of a page over a stock menu that rests. */
enum { X70_SETTINGS_PLAY_OVER_MENU = 2 };

#endif
