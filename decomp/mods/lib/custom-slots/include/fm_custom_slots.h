#ifndef FM_CUSTOM_SLOTS_H
#define FM_CUSTOM_SLOTS_H

#include "fm_stock_settings.h"

struct FM_CustomSlots;
typedef uint32_t FM_CustomSlotIdentity;
typedef uint16_t FM_CustomSlotBank;
typedef uint64_t FM_CustomSlotStamp;

/* Bank indices are zero-based. NONE is a verified absence of a selected
 * or edited bank. UNKNOWN means that answer is unqualified on this body. */
#define FM_CUSTOM_SLOT_NONE UINT16_MAX
#define FM_CUSTOM_SLOT_UNKNOWN (UINT16_MAX - 1)
#define FM_CUSTOM_SLOT_NO_STAMP UINT64_C(0)

struct FM_CustomSlotCount { bool known; uint16_t count; };

enum FM_CustomSlotRead {
    FM_CUSTOM_SLOT_READ_OK,
    FM_CUSTOM_SLOT_READ_UNKNOWN,
    FM_CUSTOM_SLOT_READ_INVALID,
    FM_CUSTOM_SLOT_READ_CAPACITY,
};

struct FM_CustomSlotValue {
    enum FM_SettingId id;
    struct FM_SettingValue value;
    struct FM_SettingValue fallback;
    bool has_fallback, differs;
};

struct FM_CustomSlotCount FM_CustomSlotsCount(const struct FM_CustomSlots *);
FM_CustomSlotBank FM_CustomSlotsSelected(const struct FM_CustomSlots *);
FM_CustomSlotBank FM_CustomSlotsEdited(const struct FM_CustomSlots *);
/* Canonical C labels come from stock resources. Personal names are a
 * separate capability. None of these queries changes the selected bank. */
enum FM_CustomSlotRead FM_CustomSlotsLabel(const struct FM_CustomSlots *, FM_CustomSlotBank,
    bool personal, char *text, size_t capacity);
enum FM_CustomSlotRead FM_CustomSlotsCarried(const struct FM_CustomSlots *, enum FM_SettingId *,
    size_t capacity, size_t *count);
enum FM_CustomSlotRead FM_CustomSlotsRead(const struct FM_CustomSlots *, FM_CustomSlotBank,
    struct FM_CustomSlotValue *, size_t capacity, size_t *count);
/* Only a verified durable native revision can be returned. Zero is unavailable. */
FM_CustomSlotStamp FM_CustomSlotsStamp(const struct FM_CustomSlots *, FM_CustomSlotBank);

enum FM_CustomSlotKind {
    FM_CUSTOM_SLOT_SAVE,
    FM_CUSTOM_SLOT_RECALL,
    FM_CUSTOM_SLOT_RESET,
    FM_CUSTOM_SLOT_EDIT_OPEN,
    FM_CUSTOM_SLOT_EDIT_CLOSE,
    FM_CUSTOM_SLOT_COPY,
    FM_CUSTOM_SLOT_KIND_COUNT,
};

enum FM_CustomSlotPhase {
    FM_CUSTOM_SLOT_BEFORE,
    FM_CUSTOM_SLOT_COPIED,
    FM_CUSTOM_SLOT_LIVE_READY,
    FM_CUSTOM_SLOT_PHASE_COUNT,
};

enum FM_CustomSlotEndpoint {
    FM_CUSTOM_SLOT_ENDPOINT_NONE,
    FM_CUSTOM_SLOT_BANK,
    FM_CUSTOM_SLOT_LIVE,
    FM_CUSTOM_SLOT_EDIT,
    FM_CUSTOM_SLOT_DEFAULTS,
};

struct FM_CustomSlotLocation { enum FM_CustomSlotEndpoint kind; FM_CustomSlotBank bank; };

enum FM_CustomSlotOrigin {
    FM_CUSTOM_SLOT_ORIGIN_MENU,
    FM_CUSTOM_SLOT_ORIGIN_SELECTION, /* Shared native selector; no verified UI route above it. */
    FM_CUSTOM_SLOT_ORIGIN_Q,
    FM_CUSTOM_SLOT_ORIGIN_FN,
    FM_CUSTOM_SLOT_ORIGIN_EDIT,
    FM_CUSTOM_SLOT_ORIGIN_DEFAULTS,
    FM_CUSTOM_SLOT_ORIGIN_BANK_COPY,
    FM_CUSTOM_SLOT_ORIGIN_COMMAND,
};

enum FM_CustomSlotClose {
    FM_CUSTOM_SLOT_NO_CLOSE,
    FM_CUSTOM_SLOT_KEEP,
    FM_CUSTOM_SLOT_DISCARD,
};

enum FM_CustomSlotOverrideState {
    FM_CUSTOM_SLOT_STOCK_COPY,
    FM_CUSTOM_SLOT_OVERRIDE_PREVIEW,
    FM_CUSTOM_SLOT_OVERRIDE_COMMIT,
    FM_CUSTOM_SLOT_OVERRIDE_CANCEL,
};

enum FM_CustomSlotNative {
    FM_CUSTOM_SLOT_NATIVE_PENDING,
    FM_CUSTOM_SLOT_NATIVE_DONE,
    FM_CUSTOM_SLOT_NATIVE_FAILED,
    FM_CUSTOM_SLOT_NATIVE_INDETERMINATE,
};

enum FM_CustomSlotBeside {
    FM_CUSTOM_SLOT_BESIDE_NONE,
    FM_CUSTOM_SLOT_BESIDE_PENDING,
    FM_CUSTOM_SLOT_BESIDE_SAVED,
    FM_CUSTOM_SLOT_BESIDE_FAILED,
    FM_CUSTOM_SLOT_BESIDE_WITHHELD,
};

struct FM_CustomSlotMoment {
    FM_CustomSlotIdentity identity;
    enum FM_CustomSlotKind kind;
    enum FM_CustomSlotPhase phase;
    enum FM_CustomSlotOrigin origin;
    struct FM_CustomSlotLocation source, destination;
    enum FM_CustomSlotClose close;
    enum FM_CustomSlotOverrideState override;
    enum FM_CustomSlotNative native;
    FM_CustomSlotStamp stamp;
};

/* Work returns to the stock task and checks identity before applying values.
 * Completing an old declaration cannot resume a superseding moment. */
struct FM_CustomSlotReceipt {
    FM_CustomSlotIdentity identity;
    enum FM_CustomSlotPhase phase;
    uint8_t subscriber;
};

bool FM_CustomSlotsCurrent(const struct FM_CustomSlots *, FM_CustomSlotIdentity);
void FM_CustomSlotsComplete(struct FM_CustomSlots *, struct FM_CustomSlotReceipt);
bool FM_CustomSlotsPublish(struct FM_CustomSlots *, FM_CustomSlotIdentity,
    const enum FM_SettingId *, size_t count);

enum FM_CustomSlotCommandKind {
    FM_CUSTOM_SLOT_SAVE_LIVE,
    FM_CUSTOM_SLOT_SAVE_EDIT,
    FM_CUSTOM_SLOT_RECALL_BANK,
    FM_CUSTOM_SLOT_WRITE_BANK,
};

struct FM_CustomSlotWrite {
    enum FM_SettingId id;
    struct FM_SettingValue value;
};

struct FM_CustomSlotCommand {
    enum FM_CustomSlotCommandKind kind;
    FM_CustomSlotBank bank;
    const struct FM_CustomSlotWrite *writes;
    size_t count;
};

enum FM_CustomSlotAdmission { FM_CUSTOM_SLOT_UNAVAILABLE, FM_CUSTOM_SLOT_REJECTED, FM_CUSTOM_SLOT_ACCEPTED };
struct FM_CustomSlotResult {
    enum FM_CustomSlotAdmission admission;
    enum FM_CustomSlotNative native;
    enum FM_CustomSlotBeside beside;
    FM_CustomSlotIdentity identity;
};

/* Scoped writes preserve unnamed fields and never recall the bank. Native
 * failure means stock memory was untouched or restored. Indeterminate means
 * the platform cannot yet prove what survived in stock's storage. */
struct FM_CustomSlotResult FM_CustomSlotsCommand(struct FM_CustomSlots *, const struct FM_CustomSlotCommand *);
bool FM_CustomSlotsOutcome(const struct FM_CustomSlots *, FM_CustomSlotIdentity, struct FM_CustomSlotResult *);

#endif
