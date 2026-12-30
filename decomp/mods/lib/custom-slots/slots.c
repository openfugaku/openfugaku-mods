#include "fm_custom_slots_platform.h"

#include <string.h>

#define PHASES ((1u << FM_CUSTOM_SLOT_PHASE_COUNT) - 1u)
#define KINDS ((1u << FM_CUSTOM_SLOT_KIND_COUNT) - 1u)
#define NO_PREDECESSOR UINT8_MAX

static enum FM_CustomSlotPhase first_phase(unsigned int phases)
{
    for (unsigned int phase = 0; phase < FM_CUSTOM_SLOT_PHASE_COUNT; ++phase)
        if (phases & FM_CUSTOM_SLOT_BIT(phase)) return (enum FM_CustomSlotPhase)phase;
    return FM_CUSTOM_SLOT_PHASE_COUNT;
}

bool FM_CustomSlotsInit(struct FM_CustomSlots *slots, void *context,
    const struct FM_CustomSlotSubscriber *subscribers, size_t count, const struct FM_CustomSlotOverride *override)
{
    if (!slots || (count && !subscribers) || count > FM_CUSTOM_SLOT_SUBSCRIBERS ||
        (override && (!override->preview || !override->finish))) return false;
    struct FM_CustomSlots initialized = {.context = context,
        .subscribers = subscribers, .override = override, .count = (uint8_t)count};
    for (size_t i = 0; i < count; ++i) {
        const struct FM_CustomSlotSubscriber *subscriber = &subscribers[i];
        if (!subscriber->name || !subscriber->name[0] || !subscriber->notify ||
            !subscriber->kinds || (subscriber->kinds & ~KINDS) ||
            !subscriber->phases || (subscriber->phases & ~PHASES)) return false;
        for (unsigned int kind = 0; kind < FM_CUSTOM_SLOT_KIND_COUNT; ++kind)
            if ((subscriber->kinds & FM_CUSTOM_SLOT_BIT(kind)) &&
                (subscriber->phases & ~FM_CustomSlots_providerPhases[kind])) return false;
    }
    for (size_t i = 0; i < count; ++i) {
        const struct FM_CustomSlotSubscriber *subscriber = &subscribers[i];
        initialized.after[i] = NO_PREDECESSOR;
        for (size_t j = 0; j < count; ++j) {
            const struct FM_CustomSlotSubscriber *other = &subscribers[j];
            if (i != j && !strcmp(subscriber->name, other->name)) return false;
            if (!subscriber->after || strcmp(subscriber->after, other->name)) continue;
            if ((subscriber->kinds & other->kinds) &&
                first_phase(subscriber->phases) < first_phase(other->phases)) return false;
            initialized.after[i] = (uint8_t)j;
        }
        if (subscriber->after && initialized.after[i] == NO_PREDECESSOR) return false;
    }
    for (size_t i = 0; i < count; ++i) {
        uint8_t predecessor = initialized.after[i];
        size_t depth = 0;
        while (predecessor != NO_PREDECESSOR) {
            if (++depth >= count) return false;
            predecessor = initialized.after[predecessor];
        }
    }
    *slots = initialized;
    return true;
}

struct FM_CustomSlotCount FM_CustomSlotsCount(const struct FM_CustomSlots *slots)
{
    return slots ? FM_CustomSlots_providerCount(slots->context) : (struct FM_CustomSlotCount){0};
}

FM_CustomSlotBank FM_CustomSlotsSelected(const struct FM_CustomSlots *slots)
{
    return slots ? FM_CustomSlots_providerSelected(slots->context) : FM_CUSTOM_SLOT_UNKNOWN;
}

FM_CustomSlotBank FM_CustomSlotsEdited(const struct FM_CustomSlots *slots)
{
    return slots ? FM_CustomSlots_providerEdited(slots->context) : FM_CUSTOM_SLOT_UNKNOWN;
}

static bool bank_valid(const struct FM_CustomSlots *slots, FM_CustomSlotBank bank)
{
    const struct FM_CustomSlotCount count = FM_CustomSlotsCount(slots);
    return bank < FM_CUSTOM_SLOT_UNKNOWN && (!count.known || bank < count.count);
}

enum FM_CustomSlotRead FM_CustomSlotsLabel(const struct FM_CustomSlots *slots, FM_CustomSlotBank bank,
    bool personal, char *text, size_t capacity)
{
    if (!bank_valid(slots, bank) || (capacity && !text)) return FM_CUSTOM_SLOT_READ_INVALID;
    return slots ? FM_CustomSlots_providerLabel(slots->context, bank, personal, text, capacity) :
        FM_CUSTOM_SLOT_READ_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlotsCarried(const struct FM_CustomSlots *slots, enum FM_SettingId *out,
    size_t capacity, size_t *count)
{
    if (!count || (capacity && !out)) return FM_CUSTOM_SLOT_READ_INVALID;
    *count = 0;
    return slots ? FM_CustomSlots_providerCarried(slots->context, out, capacity, count) : FM_CUSTOM_SLOT_READ_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlotsRead(const struct FM_CustomSlots *slots, FM_CustomSlotBank bank,
    struct FM_CustomSlotValue *out, size_t capacity, size_t *count)
{
    if (!count || (capacity && !out) || !bank_valid(slots, bank)) return FM_CUSTOM_SLOT_READ_INVALID;
    *count = 0;
    return slots ? FM_CustomSlots_providerRead(slots->context, bank, out, capacity, count) : FM_CUSTOM_SLOT_READ_UNKNOWN;
}

FM_CustomSlotStamp FM_CustomSlotsStamp(const struct FM_CustomSlots *slots, FM_CustomSlotBank bank)
{
    return bank_valid(slots, bank) && slots ? FM_CustomSlots_providerStamp(slots->context, bank) : FM_CUSTOM_SLOT_NO_STAMP;
}

struct FM_CustomSlotResult FM_CustomSlotsCommand(struct FM_CustomSlots *slots, const struct FM_CustomSlotCommand *command)
{
    if (!command || !bank_valid(slots, command->bank) || (unsigned int)command->kind > FM_CUSTOM_SLOT_WRITE_BANK ||
        (command->kind == FM_CUSTOM_SLOT_WRITE_BANK ? !command->writes || !command->count : command->count != 0))
        return (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_REJECTED};
    return slots ? FM_CustomSlots_providerCommand(slots, slots->context, command) :
        (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_UNAVAILABLE};
}

bool FM_CustomSlotsOutcome(const struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity, struct FM_CustomSlotResult *out)
{
    return slots && identity && out && FM_CustomSlots_providerOutcome(slots->context, identity, out);
}

bool FM_CustomSlotsCurrent(const struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity)
{
    return slots && identity && slots->moment.identity == identity;
}

bool FM_CustomSlotsPublish(struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity,
    const enum FM_SettingId *ids, size_t count)
{
    if (!FM_CustomSlotsCurrent(slots, identity) || !ids || !count) return false;
    FM_CustomSlots_providerChanged(slots->context, ids, count);
    return true;
}

static void dispatch(struct FM_CustomSlots *slots)
{
    const FM_CustomSlotIdentity identity = slots->moment.identity;
    while (FM_CustomSlotsCurrent(slots, identity)) {
        const enum FM_CustomSlotPhase phase = first_phase(slots->ready & ~slots->delivered);
        if (phase == FM_CUSTOM_SLOT_PHASE_COUNT) return;
        if (!slots->phase_active) {
            slots->phase_active = true;
            slots->moment.phase = phase;
            slots->participants = slots->waiting = slots->complete = 0;
            for (unsigned int i = 0; i < slots->count; ++i) {
                const struct FM_CustomSlotSubscriber *subscriber = &slots->subscribers[i];
                if ((subscriber->phases & FM_CUSTOM_SLOT_BIT(phase)) &&
                    (subscriber->kinds & FM_CUSTOM_SLOT_BIT(slots->moment.kind)))
                    slots->participants |= FM_CUSTOM_SLOT_BIT(i);
            }
            struct FM_CustomSlotMoment event = slots->moment;
            FM_CustomSlots_providerObserved(slots->context, &event);
            if (!FM_CustomSlotsCurrent(slots, identity)) return;
        }
        if (slots->participants == slots->complete) {
            slots->delivered |= FM_CUSTOM_SLOT_BIT(phase);
            slots->phase_active = false;
            continue;
        }
        bool advanced = false;
        for (unsigned int i = 0; i < slots->count; ++i) {
            const unsigned int bit = FM_CUSTOM_SLOT_BIT(i);
            if (!(slots->participants & bit) || ((slots->complete | slots->waiting) & bit)) continue;
            const uint8_t after = slots->after[i];
            if (after != NO_PREDECESSOR && (slots->participants & ~slots->complete & FM_CUSTOM_SLOT_BIT(after))) continue;
            const struct FM_CustomSlotSubscriber *subscriber = &slots->subscribers[i];
            const struct FM_CustomSlotReceipt receipt = {identity, phase, (uint8_t)i};
            const struct FM_CustomSlotMoment event = slots->moment;
            const enum FM_CustomSlotDisposition result = subscriber->notify(subscriber->context, &event, receipt);
            if (!FM_CustomSlotsCurrent(slots, identity)) return;
            if (result == FM_CUSTOM_SLOT_DEFERRED && phase != FM_CUSTOM_SLOT_BEFORE) slots->waiting |= bit;
            else slots->complete |= bit;
            advanced = true;
        }
        if (!advanced) return;
    }
}

static bool qualified(const struct FM_CustomSlots *slots, enum FM_CustomSlotPhase phase)
{
    return (FM_CustomSlots_providerPhases[slots->moment.kind] & FM_CUSTOM_SLOT_BIT(phase)) != 0;
}

static void report(struct FM_CustomSlots *slots, enum FM_CustomSlotPhase phase)
{
    if (qualified(slots, phase)) {
        slots->ready |= FM_CUSTOM_SLOT_BIT(phase);
        dispatch(slots);
    }
}

void FM_CustomSlotsComplete(struct FM_CustomSlots *slots, struct FM_CustomSlotReceipt receipt)
{
    if (!FM_CustomSlotsCurrent(slots, receipt.identity) || !slots->phase_active ||
        slots->moment.phase != receipt.phase || receipt.subscriber >= slots->count) return;
    const unsigned int bit = FM_CUSTOM_SLOT_BIT(receipt.subscriber);
    if (!(slots->waiting & bit)) return;
    slots->waiting &= ~bit;
    slots->complete |= bit;
    dispatch(slots);
}

FM_CustomSlotIdentity FM_CustomSlotsEnter(struct FM_CustomSlots *slots, struct FM_CustomSlotMoment moment)
{
    if (!slots || (unsigned int)moment.kind >= FM_CUSTOM_SLOT_KIND_COUNT || slots->depth == UINT8_MAX) return 0;
    if (slots->depth) {
        ++slots->depth;
        return slots->moment.identity;
    }
    if (slots->moment.override == FM_CUSTOM_SLOT_OVERRIDE_PREVIEW)
        (void)FM_CustomSlotsOverrideFinish(slots, slots->moment.identity, false);
    moment.identity = slots->moment.identity + 1;
    if (!moment.identity) ++moment.identity;
    moment.override = FM_CUSTOM_SLOT_STOCK_COPY;
    moment.native = FM_CUSTOM_SLOT_NATIVE_PENDING;
    slots->moment = moment;
    slots->depth = 1;
    slots->ready = slots->delivered = 0;
    slots->phase_active = false;
    report(slots, FM_CUSTOM_SLOT_BEFORE);
    return moment.identity;
}

bool FM_CustomSlotsOverridePreview(struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity)
{
    if (!FM_CustomSlotsCurrent(slots, identity) || slots->depth != 1 || !slots->override ||
        slots->moment.kind != FM_CUSTOM_SLOT_RECALL || slots->moment.override != FM_CUSTOM_SLOT_STOCK_COPY ||
        !slots->override->preview(slots->override->context, &slots->moment)) return false;
    slots->moment.override = FM_CUSTOM_SLOT_OVERRIDE_PREVIEW;
    return true;
}

bool FM_CustomSlotsOverrideFinish(struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity, bool commit)
{
    if (!FM_CustomSlotsCurrent(slots, identity) || slots->moment.override != FM_CUSTOM_SLOT_OVERRIDE_PREVIEW) return false;
    slots->moment.override = commit ? FM_CUSTOM_SLOT_OVERRIDE_COMMIT : FM_CUSTOM_SLOT_OVERRIDE_CANCEL;
    slots->override->finish(slots->override->context, commit);
    return true;
}

void FM_CustomSlotsLeave(struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity, enum FM_CustomSlotNative outcome,
    FM_CustomSlotStamp stamp)
{
    if (!FM_CustomSlotsCurrent(slots, identity) || !slots->depth || --slots->depth) return;
    slots->moment.native = outcome;
    slots->moment.stamp = outcome == FM_CUSTOM_SLOT_NATIVE_DONE ? stamp : FM_CUSTOM_SLOT_NO_STAMP;
    report(slots, FM_CUSTOM_SLOT_COPIED);
}

bool FM_CustomSlotsLiveReady(struct FM_CustomSlots *slots, FM_CustomSlotIdentity identity,
    const enum FM_SettingId *ids, size_t count)
{
    if (!FM_CustomSlotsCurrent(slots, identity) || slots->depth || slots->moment.kind != FM_CUSTOM_SLOT_RECALL ||
        slots->moment.native != FM_CUSTOM_SLOT_NATIVE_DONE || !qualified(slots, FM_CUSTOM_SLOT_LIVE_READY) ||
        slots->moment.override == FM_CUSTOM_SLOT_OVERRIDE_PREVIEW ||
        (slots->ready & FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY))) return false;
    slots->ready |= FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY);
    if (count) (void)FM_CustomSlotsPublish(slots, identity, ids, count);
    if (FM_CustomSlotsCurrent(slots, identity)) dispatch(slots);
    return true;
}
