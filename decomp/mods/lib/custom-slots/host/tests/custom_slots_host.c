#include "fm_custom_slots_host.h"

#include <assert.h>
#include <string.h>

static const enum FM_SettingId fields[] = {FM_Setting_FilmSimulation, FM_Setting_WhiteBalance};

struct FM_CustomSlotCount FM_CustomSlots_providerCount(const void *context)
{
    return ((const struct FM_CustomSlotsHost *)context)->count;
}

FM_CustomSlotBank FM_CustomSlots_providerSelected(const void *context)
{
    return ((const struct FM_CustomSlotsHost *)context)->selected;
}

FM_CustomSlotBank FM_CustomSlots_providerEdited(const void *context)
{
    return ((const struct FM_CustomSlotsHost *)context)->edited;
}

enum FM_CustomSlotRead FM_CustomSlots_providerLabel(const void *context, FM_CustomSlotBank bank, bool personal,
    char *out, size_t capacity)
{
    (void)context;
    const char *const labels[] = {"C1", "C2"};
    const char *const names[] = {"Forest", "Coast"};
    if (bank >= 2) return FM_CUSTOM_SLOT_READ_INVALID;
    const char *text = personal ? names[bank] : labels[bank];
    const size_t length = strlen(text) + 1;
    if (capacity < length) return FM_CUSTOM_SLOT_READ_CAPACITY;
    memcpy(out, text, length);
    return FM_CUSTOM_SLOT_READ_OK;
}

enum FM_CustomSlotRead FM_CustomSlots_providerCarried(const void *context, enum FM_SettingId *out, size_t capacity, size_t *length)
{
    (void)context;
    *length = sizeof fields / sizeof fields[0];
    if (capacity < *length) return FM_CUSTOM_SLOT_READ_CAPACITY;
    memcpy(out, fields, sizeof fields);
    return FM_CUSTOM_SLOT_READ_OK;
}

static const char *const names[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15"};

enum FM_CustomSlotRead FM_CustomSlots_providerRead(const void *context, FM_CustomSlotBank bank, struct FM_CustomSlotValue *out,
    size_t capacity, size_t *length)
{
    const struct FM_CustomSlotsHost *host = context;
    if (bank >= 2) return FM_CUSTOM_SLOT_READ_INVALID;
    *length = sizeof fields / sizeof fields[0];
    if (capacity < *length) return FM_CUSTOM_SLOT_READ_CAPACITY;
    for (size_t i = 0; i < *length; ++i) {
        const uint32_t value = host->banks[bank][i];
        if (value >= sizeof names / sizeof names[0]) return FM_CUSTOM_SLOT_READ_INVALID;
        out[i] = (struct FM_CustomSlotValue){.id = fields[i], .value = {FM_SETTING_NAME, {.name = names[value]}},
            .fallback = {FM_SETTING_NAME, {.name = names[0]}}, .has_fallback = true, .differs = value != 0};
    }
    return FM_CUSTOM_SLOT_READ_OK;
}

FM_CustomSlotStamp FM_CustomSlots_providerStamp(const void *context, FM_CustomSlotBank bank)
{
    const struct FM_CustomSlotsHost *host = context;
    return bank < 2 ? host->stamps[bank] : FM_CUSTOM_SLOT_NO_STAMP;
}

void FM_CustomSlots_providerObserved(void *context, const struct FM_CustomSlotMoment *moment)
{
    struct FM_CustomSlotsHost *host = context;
    assert(host->events_count < sizeof host->events / sizeof host->events[0]);
    host->events[host->events_count++] = *moment;
}

void FM_CustomSlots_providerChanged(void *context, const enum FM_SettingId *ids, size_t length)
{
    struct FM_CustomSlotsHost *host = context;
    assert(ids && length);
    host->changed += length;
}

static bool apply_writes(uint32_t values[2], const struct FM_CustomSlotCommand *request)
{
    unsigned int seen = 0;
    for (size_t i = 0; i < request->count; ++i) {
        const struct FM_CustomSlotWrite *write = &request->writes[i];
        if (write->id != fields[0] && write->id != fields[1]) return false;
        const unsigned int field = write->id == fields[1];
        if (write->value.form != FM_SETTING_NAME || !write->value.name || (seen & (1u << field))) return false;
        uint32_t value = 0;
        while (value < sizeof names / sizeof names[0] && strcmp(names[value], write->value.name)) ++value;
        if (value == sizeof names / sizeof names[0]) return false;
        values[field] = value;
        seen |= 1u << field;
    }
    return true;
}

struct FM_CustomSlotResult FM_CustomSlots_providerCommand(struct FM_CustomSlots *slots, void *context,
    const struct FM_CustomSlotCommand *request)
{
    struct FM_CustomSlotsHost *host = context;
    const FM_CustomSlotBank bank = request->bank;
    const struct FM_CustomSlotResult rejected = {.admission = FM_CUSTOM_SLOT_REJECTED};
    if (bank >= 2 || (request->kind == FM_CUSTOM_SLOT_SAVE_EDIT && bank != host->edited)) return rejected;
    uint32_t values[2];
    memcpy(values, host->banks[bank], sizeof values);
    if (request->kind == FM_CUSTOM_SLOT_WRITE_BANK && !apply_writes(values, request)) return rejected;
    const bool recalling = request->kind == FM_CUSTOM_SLOT_RECALL_BANK;
    const bool editing = request->kind == FM_CUSTOM_SLOT_SAVE_EDIT;
    const struct FM_CustomSlotLocation bank_location = {FM_CUSTOM_SLOT_BANK, bank};
    const struct FM_CustomSlotLocation live_location = {FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE};
    struct FM_CustomSlotMoment moment = {.kind = recalling ? FM_CUSTOM_SLOT_RECALL : FM_CUSTOM_SLOT_SAVE,
        .origin = FM_CUSTOM_SLOT_ORIGIN_COMMAND, .source = recalling ? bank_location : live_location,
        .destination = recalling ? live_location : bank_location};
    if (editing) moment.source = (struct FM_CustomSlotLocation){FM_CUSTOM_SLOT_EDIT, bank};
    if (request->kind == FM_CUSTOM_SLOT_WRITE_BANK) moment.source = bank_location;
    const FM_CustomSlotIdentity identity = FM_CustomSlotsEnter(slots, moment);
    if (host->next_native == FM_CUSTOM_SLOT_NATIVE_DONE) {
        if (recalling) {
            if (!FM_CustomSlotsOverridePreview(slots, identity)) {
                memcpy(host->live, host->banks[bank], sizeof values);
                host->selected = bank;
            } else {
                (void)FM_CustomSlotsOverrideFinish(slots, identity, true);
            }
        } else {
            if (request->kind != FM_CUSTOM_SLOT_WRITE_BANK) memcpy(values, host->live, sizeof values);
            memcpy(host->banks[bank], values, sizeof values);
            ++host->stamps[bank];
            if (editing) memcpy(host->live, host->edit_opening, sizeof values);
        }
    }
    host->outcome = (struct FM_CustomSlotResult){FM_CUSTOM_SLOT_ACCEPTED, host->next_native,
        host->next_beside, identity};
    FM_CustomSlotsLeave(slots, identity, host->next_native, host->stamps[bank]);
    if (recalling) (void)FM_CustomSlotsLiveReady(slots, identity, fields, sizeof fields / sizeof fields[0]);
    return host->outcome;
}

bool FM_CustomSlots_providerOutcome(const void *context, FM_CustomSlotIdentity identity, struct FM_CustomSlotResult *out)
{
    const struct FM_CustomSlotsHost *host = context;
    if (host->outcome.identity != identity) return false;
    *out = host->outcome;
    return true;
}

#define COPY_PHASES (FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED))
const unsigned int FM_CustomSlots_providerPhases[FM_CUSTOM_SLOT_KIND_COUNT] = {
    [FM_CUSTOM_SLOT_SAVE] = COPY_PHASES,
    [FM_CUSTOM_SLOT_RECALL] = COPY_PHASES | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY),
    [FM_CUSTOM_SLOT_RESET] = COPY_PHASES, [FM_CUSTOM_SLOT_EDIT_OPEN] = COPY_PHASES,
    [FM_CUSTOM_SLOT_EDIT_CLOSE] = COPY_PHASES, [FM_CUSTOM_SLOT_COPY] = COPY_PHASES,
};

bool FM_CustomSlotsHostInit(struct FM_CustomSlotsHost *host, const struct FM_CustomSlotSubscriber *subscribers,
    size_t length, const struct FM_CustomSlotOverride *override)
{
    *host = (struct FM_CustomSlotsHost){.selected = FM_CUSTOM_SLOT_NONE, .edited = FM_CUSTOM_SLOT_UNKNOWN,
        .count = {true, 2}, .next_native = FM_CUSTOM_SLOT_NATIVE_DONE};
    return FM_CustomSlotsInit(&host->slots, host, subscribers, length, override);
}
