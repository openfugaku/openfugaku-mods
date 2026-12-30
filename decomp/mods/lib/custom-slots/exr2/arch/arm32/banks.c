#include "fm_stock_settings.h"
#include "fm_custom_slots_exr2.h"
#include "../../../include/fm_custom_slots_platform.h"

#include <string.h>

extern int ui_profile_setting_read(unsigned int, int, int, int);
extern void ui_profile_setting_write(unsigned int, int, int, int);
extern int ui_current_custom_profile_index(void);
extern int custom_bank_copy_aborted;
extern void FM_CustomSlotsExr2CopyStock(int, int, int);

#define PROFILE_FIELDS_MAX 64
#define COPY_PHASES (FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED))

static const struct FM_CustomSlotsExr2Choices *choices;

const unsigned int FM_CustomSlots_providerPhases[FM_CUSTOM_SLOT_KIND_COUNT] = {
    [FM_CUSTOM_SLOT_SAVE] = COPY_PHASES, [FM_CUSTOM_SLOT_RECALL] = COPY_PHASES | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY),
    [FM_CUSTOM_SLOT_RESET] = COPY_PHASES, [FM_CUSTOM_SLOT_EDIT_OPEN] = COPY_PHASES, [FM_CUSTOM_SLOT_COPY] = COPY_PHASES,
};

void FM_CustomSlots_providerObserved(void *context, const struct FM_CustomSlotMoment *moment)
{
    (void)context;
    if (choices) choices->observe(moment);
}

void FM_CustomSlots_providerChanged(void *context, const enum FM_SettingId *ids, size_t count)
{
    (void)context;
    (void)ids;
    (void)count;
    if (choices) choices->changed();
}

struct FM_CustomSlotCount FM_CustomSlots_providerCount(const void *context)
{
    (void)context;
    return (struct FM_CustomSlotCount){true, FM_CUSTOM_SLOTS_EXR2_BANKS};
}

FM_CustomSlotBank FM_CustomSlots_providerSelected(const void *context)
{
    (void)context;
    int index = ui_current_custom_profile_index();
    return index == FM_CUSTOM_SLOTS_EXR2_LIVE ? FM_CUSTOM_SLOT_NONE : (FM_CustomSlotBank)index;
}

/* Stock's edit page, labels, bank values and commands are not read here. */
FM_CustomSlotBank FM_CustomSlots_providerEdited(const void *context)
{
    (void)context;
    return FM_CUSTOM_SLOT_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlots_providerLabel(const void *context, FM_CustomSlotBank bank, bool personal,
    char *text, size_t capacity)
{
    (void)context, (void)bank, (void)personal, (void)text, (void)capacity;
    return FM_CUSTOM_SLOT_READ_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlots_providerCarried(const void *context, enum FM_SettingId *out, size_t capacity,
    size_t *count)
{
    (void)context, (void)out, (void)capacity, (void)count;
    return FM_CUSTOM_SLOT_READ_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlots_providerRead(const void *context, FM_CustomSlotBank bank,
    struct FM_CustomSlotValue *out, size_t capacity, size_t *count)
{
    (void)context, (void)bank, (void)out, (void)capacity, (void)count;
    return FM_CUSTOM_SLOT_READ_UNKNOWN;
}

FM_CustomSlotStamp FM_CustomSlots_providerStamp(const void *context, FM_CustomSlotBank bank)
{
    (void)context, (void)bank;
    return FM_CUSTOM_SLOT_NO_STAMP;
}

struct FM_CustomSlotResult FM_CustomSlots_providerCommand(struct FM_CustomSlots *service, void *context,
    const struct FM_CustomSlotCommand *command)
{
    (void)service, (void)context, (void)command;
    return (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_UNAVAILABLE};
}

bool FM_CustomSlots_providerOutcome(const void *context, FM_CustomSlotIdentity identity, struct FM_CustomSlotResult *out)
{
    (void)context, (void)identity, (void)out;
    return false;
}

static struct FM_CustomSlots slots;
static FM_CustomSlotIdentity stock_recall;
static const struct FM_CustomSlotsExr2Origins *origin_sites;

void FM_CustomSlotsExr2SetOrigins(const struct FM_CustomSlotsExr2Origins *sites)
{
    origin_sites = sites;
}

void FM_CustomSlotsExr2BindChoices(const struct FM_CustomSlotsExr2Choices *owner)
{
    choices = owner;
}

struct FM_CustomSlots *FM_CustomSlotsExr2(void)
{
    return &slots;
}

const unsigned int *FM_CustomSlotsExr2Fields(unsigned int *count)
{
    if (choices) return choices->fields(count);
    *count = 0;
    return NULL;
}

bool FM_CustomSlotsExr2Carries(unsigned int setting)
{
    return choices && choices->carries(setting) != 0;
}

int FM_CustomSlotsExr2ReadCode(unsigned int setting, unsigned int profile, bool defaults)
{
    return ui_profile_setting_read(setting, 0, defaults, (int)profile);
}

void FM_CustomSlotsExr2WriteCode(unsigned int setting, unsigned int profile, int value)
{
    ui_profile_setting_write(setting, value, 0, (int)profile);
}

bool FM_CustomSlotsExr2Differs(unsigned int left, unsigned int right, bool defaults)
{
    unsigned int count;
    const unsigned int *fields = FM_CustomSlotsExr2Fields(&count);
    for (unsigned int i = 0; i < count; ++i)
        if (FM_CustomSlotsExr2ReadCode(fields[i], left, false) != FM_CustomSlotsExr2ReadCode(fields[i], right, defaults))
            return true;
    return false;
}

static struct FM_CustomSlotLocation bank(unsigned int index)
{
    return (struct FM_CustomSlotLocation){FM_CUSTOM_SLOT_BANK, (FM_CustomSlotBank)index};
}

static struct FM_CustomSlotLocation live(void)
{
    return (struct FM_CustomSlotLocation){FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE};
}

/* The input application follows the copy, in the enclosing stock caller. */
static const enum FM_SettingId invalidated[] = {
    FM_Setting_FilmSimulation, FM_Setting_WhiteBalance, FM_Setting_WhiteBalanceRed,
    FM_Setting_WhiteBalanceBlue, FM_Setting_Iso,
};

void FM_CustomSlotsExr2RecallReady(FM_CustomSlotIdentity identity)
{
    if (!identity) {
        identity = stock_recall;
        stock_recall = 0;
    }
    if (choices)
        (void)FM_CustomSlotsLiveReady(&slots, identity, invalidated, sizeof invalidated / sizeof invalidated[0]);
}

FM_CustomSlotIdentity FM_CustomSlotsExr2Recall(unsigned int index, enum FM_CustomSlotOrigin origin)
{
    if (!choices || index >= FM_CUSTOM_SLOTS_EXR2_BANKS) return 0;
    const FM_CustomSlotIdentity identity = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_RECALL, .origin = origin, .source = bank(index), .destination = live(),
    });
    FM_CustomSlotsExr2CopyStock(index, FM_CUSTOM_SLOTS_EXR2_CURRENT, 0);
    FM_CustomSlotsLeave(&slots, identity, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    return identity;
}

/* A failed stock flash request restores the RAM bank, but the stock journal
 * may already have taken the write. The caller receives that distinction. */
static int rollback[PROFILE_FIELDS_MAX];
static volatile int writing;
enum FM_CustomSlotNative FM_CustomSlotsExr2Write(unsigned int index, unsigned int selector,
    const struct FM_CustomSlotsExr2Code *writes, size_t count)
{
    unsigned int fields_count;
    const unsigned int *fields = FM_CustomSlotsExr2Fields(&fields_count);
    if (!choices || index >= FM_CUSTOM_SLOTS_EXR2_BANKS || fields_count > PROFILE_FIELDS_MAX ||
        __sync_lock_test_and_set(&writing, 1)) return FM_CUSTOM_SLOT_NATIVE_FAILED;
    for (size_t i = 0; i < count; ++i) {
        if (!FM_CustomSlotsExr2Carries(writes[i].setting)) {
            __sync_lock_release(&writing);
            return FM_CUSTOM_SLOT_NATIVE_FAILED;
        }
    }
    const int held_selector = FM_CustomSlotsExr2ReadCode(selector, index, false);
    for (unsigned int i = 0; i < fields_count; ++i) rollback[i] = FM_CustomSlotsExr2ReadCode(fields[i], index, false);
    const FM_CustomSlotIdentity identity = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_COPY, .origin = FM_CUSTOM_SLOT_ORIGIN_COMMAND, .source = bank(index), .destination = bank(index),
    });
    for (size_t i = 0; i < count; ++i) FM_CustomSlotsExr2WriteCode(writes[i].setting, index, writes[i].value);
    custom_bank_copy_aborted = 0;
    FM_CustomSlotsExr2CopyStock(index, index, 0);
    enum FM_CustomSlotNative outcome = FM_CUSTOM_SLOT_NATIVE_DONE;
    if (custom_bank_copy_aborted) {
        for (unsigned int i = 0; i < fields_count; ++i) FM_CustomSlotsExr2WriteCode(fields[i], index, rollback[i]);
        FM_CustomSlotsExr2WriteCode(selector, index, held_selector);
        outcome = FM_CUSTOM_SLOT_NATIVE_INDETERMINATE;
    }
    __sync_lock_release(&writing);
    FM_CustomSlotsLeave(&slots, identity, outcome, 0);
    return outcome;
}

static bool describe_copy(int src, int dst, uintptr_t caller, struct FM_CustomSlotMoment *moment)
{
    const struct FM_CustomSlotsExr2Origins *sites = origin_sites;
    if (!caller) return false;
    if (caller == sites->recall && (unsigned int)src < FM_CUSTOM_SLOTS_EXR2_BANKS) {
        moment->kind = FM_CUSTOM_SLOT_RECALL;
        moment->origin = FM_CUSTOM_SLOT_ORIGIN_SELECTION;
        moment->source = bank(src);
        moment->destination = live();
    } else if (caller == sites->save && (unsigned int)dst < FM_CUSTOM_SLOTS_EXR2_BANKS) {
        moment->kind = FM_CUSTOM_SLOT_SAVE;
        moment->origin = FM_CUSTOM_SLOT_ORIGIN_EDIT;
        moment->source = (struct FM_CustomSlotLocation){FM_CUSTOM_SLOT_EDIT, (FM_CustomSlotBank)dst};
        moment->destination = bank(dst);
    } else if (caller == sites->edit && (unsigned int)src < FM_CUSTOM_SLOTS_EXR2_BANKS) {
        moment->kind = FM_CUSTOM_SLOT_EDIT_OPEN;
        moment->origin = FM_CUSTOM_SLOT_ORIGIN_EDIT;
        moment->source = bank(src);
        moment->destination = (struct FM_CustomSlotLocation){FM_CUSTOM_SLOT_EDIT, (FM_CustomSlotBank)src};
    } else if ((caller == sites->reset_edit || caller == sites->reset_all) && (unsigned int)dst < FM_CUSTOM_SLOTS_EXR2_BANKS) {
        moment->kind = FM_CUSTOM_SLOT_RESET;
        moment->origin = FM_CUSTOM_SLOT_ORIGIN_DEFAULTS;
        moment->source = (struct FM_CustomSlotLocation){FM_CUSTOM_SLOT_DEFAULTS, FM_CUSTOM_SLOT_NONE};
        moment->destination = bank(dst);
    } else return false;
    return true;
}

void FM_CustomSlotsExr2CopyHook(int src, int dst, int defaults, const uintptr_t *frames, uintptr_t link)
{
    const struct FM_CustomSlotsExr2Origins *sites = origin_sites;
    const uintptr_t caller = sites && link == sites->forward && frames[1] == sites->copy ? frames[3] : 0;
    struct FM_CustomSlotMoment moment = {0};
    if (!choices || !describe_copy(src, dst, caller, &moment)) {
        const int from = src == FM_CUSTOM_SLOTS_EXR2_CURRENT ? ui_current_custom_profile_index() : src;
        const int to = dst == FM_CUSTOM_SLOTS_EXR2_CURRENT ? ui_current_custom_profile_index() : dst;
        FM_CustomSlotsExr2CopyStock(src, dst, defaults);
        if (choices) choices->legacy_copy(from, to, defaults);
        return;
    }
    const FM_CustomSlotIdentity identity = FM_CustomSlotsEnter(&slots, moment);
    const bool saves = moment.destination.kind == FM_CUSTOM_SLOT_BANK;
    if (saves) custom_bank_copy_aborted = 0;
    FM_CustomSlotsExr2CopyStock(src, dst, defaults);
    if (identity) {
        FM_CustomSlotsLeave(&slots, identity, saves && custom_bank_copy_aborted ? FM_CUSTOM_SLOT_NATIVE_INDETERMINATE : FM_CUSTOM_SLOT_NATIVE_DONE, 0);
        if (moment.kind == FM_CUSTOM_SLOT_RECALL) stock_recall = identity;
    }
}
