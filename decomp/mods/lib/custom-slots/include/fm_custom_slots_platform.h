#ifndef FM_CUSTOM_SLOTS_PLATFORM_H
#define FM_CUSTOM_SLOTS_PLATFORM_H

#include "fm_custom_slots.h"

#define FM_CUSTOM_SLOT_BIT(value) (1u << (value))
#define FM_CUSTOM_SLOT_SUBSCRIBERS 16

enum FM_CustomSlotDisposition { FM_CUSTOM_SLOT_COMPLETE, FM_CUSTOM_SLOT_DEFERRED };

struct FM_CustomSlotSubscriber {
    const char *name;
    const char *after;
    unsigned int kinds, phases;
    void *context;
    enum FM_CustomSlotDisposition (*notify)(void *, const struct FM_CustomSlotMoment *, struct FM_CustomSlotReceipt);
};

/* One build-selected owner. A true preview replaces stock's recall copy.
 * Finish publishes a commit or restores the owner's opening snapshot. */
struct FM_CustomSlotOverride {
    void *context;
    bool (*preview)(void *, const struct FM_CustomSlotMoment *);
    void (*finish)(void *, bool commit);
};

/* The camera part defines these by name; the image's link binds them. Each
 * receives the context FM_CustomSlotsInit was given. Phases are the moments
 * the camera part reports for each kind. */
extern const unsigned int FM_CustomSlots_providerPhases[FM_CUSTOM_SLOT_KIND_COUNT];
struct FM_CustomSlotCount FM_CustomSlots_providerCount(const void *);
FM_CustomSlotBank FM_CustomSlots_providerSelected(const void *);
FM_CustomSlotBank FM_CustomSlots_providerEdited(const void *);
enum FM_CustomSlotRead FM_CustomSlots_providerLabel(const void *, FM_CustomSlotBank, bool, char *, size_t);
enum FM_CustomSlotRead FM_CustomSlots_providerCarried(const void *, enum FM_SettingId *, size_t, size_t *);
enum FM_CustomSlotRead FM_CustomSlots_providerRead(const void *, FM_CustomSlotBank, struct FM_CustomSlotValue *,
    size_t, size_t *);
FM_CustomSlotStamp FM_CustomSlots_providerStamp(const void *, FM_CustomSlotBank);
struct FM_CustomSlotResult FM_CustomSlots_providerCommand(struct FM_CustomSlots *, void *,
    const struct FM_CustomSlotCommand *);
bool FM_CustomSlots_providerOutcome(const void *, FM_CustomSlotIdentity, struct FM_CustomSlotResult *);
/* Native parts deliver this payload using their stock-task event port. */
void FM_CustomSlots_providerObserved(void *, const struct FM_CustomSlotMoment *);
void FM_CustomSlots_providerChanged(void *, const enum FM_SettingId *, size_t);

/* Platform-owned storage on the stock task. Declarations are immutable.
 * A before subscriber must capture inline while the source is still live.
 * Later phases may defer work and complete their receipt on the stock task. */
struct FM_CustomSlots {
    void *context;
    const struct FM_CustomSlotSubscriber *subscribers;
    const struct FM_CustomSlotOverride *override;
    struct FM_CustomSlotMoment moment;
    uint16_t participants, waiting, complete;
    uint8_t after[FM_CUSTOM_SLOT_SUBSCRIBERS];
    uint8_t count, depth, ready, delivered;
    bool phase_active;
};

bool FM_CustomSlotsInit(struct FM_CustomSlots *, void *, const struct FM_CustomSlotSubscriber *, size_t,
    const struct FM_CustomSlotOverride *);
/* Enter hooks only with verified provenance. Nested entries share the
 * outer identity. Leave exactly once for each successful entry. */
FM_CustomSlotIdentity FM_CustomSlotsEnter(struct FM_CustomSlots *, struct FM_CustomSlotMoment);
bool FM_CustomSlotsOverridePreview(struct FM_CustomSlots *, FM_CustomSlotIdentity);
bool FM_CustomSlotsOverrideFinish(struct FM_CustomSlots *, FM_CustomSlotIdentity, bool commit);
void FM_CustomSlotsLeave(struct FM_CustomSlots *, FM_CustomSlotIdentity, enum FM_CustomSlotNative,
    FM_CustomSlotStamp);
/* Report only after stock's input application. Values are the settings
 * whose live state was published by this moment. */
bool FM_CustomSlotsLiveReady(struct FM_CustomSlots *, FM_CustomSlotIdentity,
    const enum FM_SettingId *, size_t count);

#endif
