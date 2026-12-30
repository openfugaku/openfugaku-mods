#ifndef FM_ACTIONS_H
#define FM_ACTIONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A reference lasts only as long as the instance it names. Save a name and
 * resolve it again on startup. Declaration zero means no action. Instance
 * zero denotes the declaration's default instance. */
struct FM_ActionRef {
    uint16_t declaration;
    uint64_t instance;
};

typedef uint64_t FM_ActionRevision;
typedef uint64_t FM_ActionKey;
typedef uint32_t FM_ActionToken;
typedef uint32_t FM_ActionSession;

#define FM_ACTION_NO_KEY UINT64_MAX

enum FM_ActionDestination {
    FM_ACTION_DESTINATION_Q = 1u << 0,
    FM_ACTION_DESTINATION_FN = 1u << 1,
    FM_ACTION_DESTINATION_CONTROL = 1u << 2,
};

struct FM_ActionText {
    const char *utf8;
    const char *stock_name;
};

enum FM_ActionArtworkKind {
    FM_ACTION_ART_NONE,
    FM_ACTION_ART_GLYPH,
    FM_ACTION_ART_MOD,
    FM_ACTION_ART_STOCK,
};

struct FM_ActionArtwork {
    enum FM_ActionArtworkKind kind;
    union {
        uint32_t glyph;
        const char *name;
    };
};

enum FM_ActionType {
    FM_ACTION_CHOICE,
    FM_ACTION_TOGGLE,
    FM_ACTION_RANGE,
    FM_ACTION_COMMAND,
};

struct FM_ActionDescription {
    enum FM_ActionType type;
    struct FM_ActionText label, short_label, description, disabled_reason;
    struct FM_ActionArtwork icon, q_icon, disabled_artwork;
    const char *saved_name;
    unsigned int destinations;
    FM_ActionRevision revision;
    FM_ActionKey current;
    size_t option_count, withheld_count;
    bool enabled, busy, previews, held;
};

struct FM_ActionChoice {
    FM_ActionKey key;
    struct FM_ActionText caption, description;
    struct FM_ActionArtwork menu_artwork, q_badge, q_value_artwork;
    const char *saved_name;
    const char *const *aliases;
    size_t alias_count;
    uint32_t native_key; /* For an extension, the stock value it stands for. */
    bool allowed, extension;
};

struct FM_ActionSelection {
    FM_ActionKey key;
    FM_ActionRevision revision;
};

enum FM_ActionAdmission {
    FM_ACTION_REFUSED,
    FM_ACTION_REJECTED,
    FM_ACTION_ACCEPTED,
};

struct FM_ActionRequest {
    enum FM_ActionAdmission admission;
    FM_ActionToken token;
};

enum FM_ActionCompletion {
    FM_ACTION_PENDING,
    FM_ACTION_COMMITTED,
    FM_ACTION_FAILED,
    FM_ACTION_SUPERSEDED,
};

enum FM_ActionRestore {
    FM_ACTION_RESTORED,
    FM_ACTION_RESTORING,
    FM_ACTION_RESTORE_FAILED,
};

enum FM_ActionHold {
    FM_ACTION_PRESS,
    FM_ACTION_HOLD,
    FM_ACTION_RELEASE,
    FM_ACTION_CANCEL,
};

struct FM_ActionExtender {
    void *context;
    const char *target_name;
    size_t option_count;
    bool (*option)(void *, size_t, struct FM_ActionChoice *);
    bool (*current)(void *, struct FM_ActionRef, uint32_t *key);
    void (*clear)(void *, struct FM_ActionRef);
    enum FM_ActionAdmission (*preview)(void *, struct FM_ActionRef, FM_ActionSession, uint32_t key);
    enum FM_ActionAdmission (*apply)(void *, struct FM_ActionRef, uint32_t key, FM_ActionToken);
};

struct FM_ActionObserver {
    void *context;
    /* A zero reference invalidates all actions. */
    void (*changed)(void *, struct FM_ActionRef);
    void (*completed)(void *, FM_ActionToken, enum FM_ActionCompletion);
    void (*restored)(void *, FM_ActionSession, enum FM_ActionRestore);
    /* A native choice of the action was committed, after its extensions
     * were cleared. */
    void (*native_chosen)(void *, struct FM_ActionRef);
};

/* Run on the UI task. Destination setup may read actions at startup.
 * Post worker replies to that task before completing a token or emitting a change. */
/* Publish the mods' declared actions. Call once at startup, before the first
 * read of one; a build without declarations returns false. */
bool FM_ActionsPublishDeclared(void);
bool FM_ActionsExtend(const struct FM_ActionExtender *);
struct FM_ActionRef FM_ActionsFind(const char *saved_name);
struct FM_ActionRef FM_ActionsNext(struct FM_ActionRef after, unsigned int destinations);
const char *FM_ActionsName(struct FM_ActionRef);
bool FM_ActionsEnabled(struct FM_ActionRef);
bool FM_ActionsDescribe(struct FM_ActionRef, struct FM_ActionDescription *);
/* The current choice alone, without listing the options. */
bool FM_ActionsCurrent(struct FM_ActionRef, FM_ActionKey *);
bool FM_ActionsOption(struct FM_ActionRef, FM_ActionRevision, size_t index, struct FM_ActionChoice *);
bool FM_ActionsOptionByKey(struct FM_ActionRef, struct FM_ActionSelection, struct FM_ActionChoice *);
bool FM_ActionsOptionByName(struct FM_ActionRef, FM_ActionRevision, const char *, struct FM_ActionChoice *);

/* A value's settings owner is asked to save only after commit, separately
 * from the action result. Providers settle exactly once, after fencing
 * superseded or failed work. Release a token after reading its terminal result. */
struct FM_ActionRequest FM_ActionsApply(struct FM_ActionRef, struct FM_ActionSelection);
bool FM_ActionsOutcome(FM_ActionToken, enum FM_ActionCompletion *);
bool FM_ActionsComplete(FM_ActionToken, enum FM_ActionCompletion);
void FM_ActionsRelease(FM_ActionToken);

/* Refused or rejected commits leave the session open. Accepted commits
 * detach it, but a new preview or stock takeover waits for the token to settle.
 * A disappearing owner cancels its open session. A pending cancel is still
 * owned by the service until the provider reports restoration or context loss. */
enum FM_ActionAdmission FM_ActionsBegin(struct FM_ActionRef, FM_ActionSession *);
enum FM_ActionAdmission FM_ActionsPreview(FM_ActionSession, struct FM_ActionSelection);
struct FM_ActionRequest FM_ActionsCommit(FM_ActionSession, struct FM_ActionSelection);
enum FM_ActionRestore FM_ActionsCancel(FM_ActionSession);
bool FM_ActionsRestored(FM_ActionSession, enum FM_ActionRestore);
bool FM_ActionsCanTakeOver(void);

enum FM_ActionAdmission FM_ActionsHeld(struct FM_ActionRef, enum FM_ActionHold);
bool FM_ActionsObserve(const struct FM_ActionObserver *);
void FM_ActionsChanged(struct FM_ActionRef);
/* A native choice of the action was made outside lib/actions (a stock menu):
 * its extensions are cleared, as when lib/actions applies a native choice. */
void FM_ActionsNativeChosen(struct FM_ActionRef);

#endif
