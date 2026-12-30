/* X-Processor 4 banks for a body without a slot byte to read (the X-T4 2.12, the X-Pro3 2.00). It serves the same
 * interface as the enclosing xp4 part (fm_custom_slots_xp4.h) and the same moments, but takes the bank
 * from stock's profile copy instead:
 *   - Save and edit-load pick their slot from one of two bytes chosen by a mode byte, then make the
 *     one profile copy that reaches custom_profile_copy: (CURRENT, slot, 0) for a save and
 *     (slot, CURRENT, 0) for an edit-load (the shapes tools/bringup/locators/xp4_setting_recall.py
 *     checks on both bodies). The copy's own arguments are therefore the slot stock moves.
 *   - Stock's save restores the settings the edit page took at its opening after its copy, so the
 *     moment opens at the copy (the before phase sees the edited values) and closes when the stock
 *     save returns.
 *   - Stock's edit-load backs the live settings up before it copies, so its moment opens at the copy
 *     and closes when the stock call returns, after the slot is loaded.
 *   - The menu's SAVE CURRENT SETTINGS runs custom_setting_save_alt, not custom_setting_save; both
 *     open the same watch.
 * The body's copy is a void function and no bank journal is located for it, so a copy that ran is
 * reported as done and no stamp is carried. The commands (save of the live settings, the selection
 * read) are not offered; only the X-T3 menu uses them. */
#include "fm_stock_settings.h"
#include "../../../../include/fm_custom_slots_xp4.h"

#include <string.h>   /* the compiler lowers the zero-filled moments to memset */

#define BANKS 7
#define STOCK_LIVE 8
#define DEFAULTS 1
#define COPY_PHASES (FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED))

extern unsigned int FM_CustomSlotsXp4SaveStock(void);
extern unsigned int FM_CustomSlotsXp4SaveAltStock(void);
extern unsigned int FM_CustomSlotsXp4RecallStock(unsigned int);
extern unsigned int FM_CustomSlotsXp4EditStock(void);
extern int FM_CustomSlotsXp4CopyStock(unsigned int, unsigned int, unsigned int);

enum watch { WATCH_NONE, WATCH_SAVE, WATCH_EDIT_LOAD };

static struct FM_CustomSlots slots;
static bool bound;
static void (*emit_observed)(const struct FM_CustomSlotMoment *);
static enum FM_CustomSlotBeside (*read_beside)(FM_CustomSlotIdentity);
static void (*emit_none)(void);
static void (*emit_changed)(void);
static enum watch watching;
static FM_CustomSlotIdentity copying;   /* the moment the watched copy opened, 0 before it */
static struct FM_CustomSlotResult last;

struct FM_CustomSlotCount FM_CustomSlots_providerCount(const void *context)
{
    (void)context;
    return (struct FM_CustomSlotCount){true, BANKS};
}

FM_CustomSlotBank FM_CustomSlots_providerSelected(const void *context)
{
    (void)context;
    return FM_CUSTOM_SLOT_UNKNOWN;
}

FM_CustomSlotBank FM_CustomSlots_providerEdited(const void *context)
{
    (void)context;
    return FM_CUSTOM_SLOT_UNKNOWN;
}

static struct FM_CustomSlotLocation at(enum FM_CustomSlotEndpoint kind, unsigned int bank)
{
    return (struct FM_CustomSlotLocation){kind, bank};
}

void FM_CustomSlots_providerObserved(void *context, const struct FM_CustomSlotMoment *moment)
{
    (void)context;
    if (emit_observed) emit_observed(moment);
}

void FM_CustomSlots_providerChanged(void *context, const enum FM_SettingId *ids, size_t count)
{
    (void)context;
    (void)ids;
    (void)count;
    if (emit_changed) emit_changed();
}

static const enum FM_SettingId invalidated[] = {
    FM_Setting_FilmSimulation, FM_Setting_WhiteBalance, FM_Setting_Iso,
};

static struct FM_CustomSlotResult result(FM_CustomSlotIdentity identity, enum FM_CustomSlotNative native)
{
    last = (struct FM_CustomSlotResult){FM_CUSTOM_SLOT_ACCEPTED, native,
        read_beside ? read_beside(identity) : FM_CUSTOM_SLOT_BESIDE_NONE, identity};
    return last;
}

bool FM_CustomSlots_providerOutcome(const void *context, FM_CustomSlotIdentity identity, struct FM_CustomSlotResult *out)
{
    (void)context;
    if (last.identity != identity) return false;
    *out = last;
    if (out->beside == FM_CUSTOM_SLOT_BESIDE_PENDING && read_beside && FM_CustomSlotsCurrent(&slots, identity))
        out->beside = read_beside(identity);
    return true;
}

const unsigned int FM_CustomSlots_providerPhases[FM_CUSTOM_SLOT_KIND_COUNT] = {
    [FM_CUSTOM_SLOT_SAVE] = COPY_PHASES,
    [FM_CUSTOM_SLOT_RECALL] = COPY_PHASES | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY),
    [FM_CUSTOM_SLOT_RESET] = COPY_PHASES, [FM_CUSTOM_SLOT_EDIT_OPEN] = COPY_PHASES,
};

/* Labels, bank values, stamps and commands are not offered here. */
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

struct FM_CustomSlots *FM_CustomSlotsXp4(void)
{
    return &slots;
}

void FM_CustomSlotsXp4Bind(void (*notify)(const struct FM_CustomSlotMoment *), enum FM_CustomSlotBeside (*beside)(FM_CustomSlotIdentity),
    void (*before_recall)(bool leaving), void (*chosen)(unsigned int property), void (*selected_none)(void),
    void (*edited)(enum FM_CustomSlotsXp4EditPage step), void (*invalidate)(void))
{
    (void)before_recall;    /* the held custom setting is not located on these bodies */
    (void)chosen;
    (void)edited;
    emit_observed = notify;
    read_beside = beside;
    emit_none = selected_none;
    emit_changed = invalidate;
    bound = true;
}

void FM_CustomSlotsXp4WithinRecall(void (*work)(void))
{
    work();
}

/* Run a stock save entry inside the watch. The moment, when the copy opened one, closes after stock's
 * body has restored the settings. */
static unsigned int watched_save(unsigned int (*stock)(void))
{
    watching = WATCH_SAVE;
    copying = 0;
    const unsigned int status = stock();
    watching = WATCH_NONE;
    if (copying) {
        const FM_CustomSlotIdentity id = copying;
        copying = 0;
        FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
        (void)result(id, FM_CUSTOM_SLOT_NATIVE_DONE);
    }
    return status;
}

unsigned int FM_CustomSlotsXp4SaveHook(void)
{
    return watched_save(FM_CustomSlotsXp4SaveStock);
}

unsigned int FM_CustomSlotsXp4SaveAltHook(void)
{
    return watched_save(FM_CustomSlotsXp4SaveAltStock);
}

unsigned int FM_CustomSlotsXp4EditHook(void)
{
    watching = WATCH_EDIT_LOAD;
    copying = 0;
    const unsigned int status = FM_CustomSlotsXp4EditStock();
    watching = WATCH_NONE;
    if (copying) {
        const FM_CustomSlotIdentity id = copying;
        copying = 0;
        FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    }
    return status;
}

unsigned int FM_CustomSlotsXp4RecallHook(unsigned int bank)
{
    if (!bound || bank >= BANKS) {
        const unsigned int status = FM_CustomSlotsXp4RecallStock(bank);
        if (bank == BANKS && emit_none) emit_none();
        return status;
    }
    /* The only enrolled outer entry comes from the common selector. */
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_SELECTION,
        .source = at(FM_CUSTOM_SLOT_BANK, bank), .destination = at(FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE),
    });
    const unsigned int status = FM_CustomSlotsXp4RecallStock(bank);
    FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    (void)FM_CustomSlotsLiveReady(&slots, id, invalidated, sizeof invalidated / sizeof invalidated[0]);
    (void)result(id, FM_CUSTOM_SLOT_NATIVE_DONE);
    return status;
}

/* custom_profile_copy (src, dst, mode). Mode 1 loads stock defaults into dst: a bank's defaults and
 * reset-all. The reset callers are not located on this body, so any defaults copy into a bank counts,
 * as it did before the banks had a moment. */
int FM_CustomSlotsXp4CopyHook(unsigned int src, unsigned int dst, unsigned int mode)
{
    if (!bound) return FM_CustomSlotsXp4CopyStock(src, dst, mode);
    if (mode == DEFAULTS && dst < BANKS) {
        const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
            .kind = FM_CUSTOM_SLOT_RESET, .origin = FM_CUSTOM_SLOT_ORIGIN_DEFAULTS,
            .source = at(FM_CUSTOM_SLOT_DEFAULTS, FM_CUSTOM_SLOT_NONE), .destination = at(FM_CUSTOM_SLOT_BANK, dst),
        });
        const int status = FM_CustomSlotsXp4CopyStock(src, dst, mode);
        FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
        return status;
    }
    if (mode == 0 && !copying && watching == WATCH_SAVE && src == STOCK_LIVE && dst < BANKS)
        copying = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
            .kind = FM_CUSTOM_SLOT_SAVE, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT,
            .source = at(FM_CUSTOM_SLOT_EDIT, dst), .destination = at(FM_CUSTOM_SLOT_BANK, dst),
        });
    else if (mode == 0 && !copying && watching == WATCH_EDIT_LOAD && dst == STOCK_LIVE && src < BANKS)
        copying = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
            .kind = FM_CUSTOM_SLOT_EDIT_OPEN, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT,
            .source = at(FM_CUSTOM_SLOT_BANK, src), .destination = at(FM_CUSTOM_SLOT_EDIT, src),
        });
    return FM_CustomSlotsXp4CopyStock(src, dst, mode);
}
