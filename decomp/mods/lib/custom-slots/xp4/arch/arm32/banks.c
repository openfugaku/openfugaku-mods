#include "fm_stock_settings.h"
#include "../../../include/fm_custom_slots_xp4.h"

#include <string.h>   /* the compiler lowers the zero-filled moments to memset */

extern volatile unsigned char custom_setting_slot, custom_setting_held;
extern unsigned int setp_effective_get(unsigned int);
extern unsigned int FM_CustomSlotsXp4SaveStock(void);
extern unsigned int FM_CustomSlotsXp4RecallStock(unsigned int);
extern unsigned int FM_CustomSlotsXp4EditStock(void);
extern void FM_CustomSlotsXp4RestoreStock(void);
extern void FM_CustomSlotsXp4CurrentStock(void);
extern int FM_CustomSlotsXp4CopyStock(unsigned int, unsigned int, unsigned int);
extern void FM_CustomSlotsXp4BaseStock(unsigned int, unsigned int);
extern void custom_setting_reset_edit(void);
extern void custom_setting_reset_all(void);
extern int custom_bank_journal_append(void *, unsigned int, const void *);
extern int custom_bank_journal_readback(void *, void *);

#define BANKS 7
#define STOCK_LIVE 8
#define SELECT_CUSTOM_SETTING 45
#define BASE_KEEP_ONE 0x5b
#define COPY_PHASES (FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED))

static struct FM_CustomSlots slots;
static bool bound;
static void (*emit_observed)(const struct FM_CustomSlotMoment *);
static enum FM_CustomSlotBeside (*read_beside)(FM_CustomSlotIdentity);
static void (*keep_base)(bool leaving);
static void (*stock_chosen)(unsigned int property);
static void (*emit_none)(void);
static void (*edit_page)(enum FM_CustomSlotsXp4EditPage step);
static bool page_open;
static void (*emit_changed)(void);
static FM_CustomSlotIdentity copying;
static enum FM_CustomSlotNative copied;
static bool tracking_backup, journal_failed, recalling;
static struct FM_CustomSlotResult last;

struct FM_CustomSlotCount FM_CustomSlots_providerCount(const void *context)
{
    (void)context;
    return (struct FM_CustomSlotCount){true, BANKS};
}

FM_CustomSlotBank FM_CustomSlots_providerSelected(const void *context)
{
    (void)context;
    const unsigned int bank = setp_effective_get(SELECT_CUSTOM_SETTING);
    return bank < BANKS ? bank : bank == BANKS ? FM_CUSTOM_SLOT_NONE : FM_CUSTOM_SLOT_UNKNOWN;
}

/* The byte is meaningful only while the stock edit page owns it. */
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

static void finish_recall(FM_CustomSlotIdentity identity)
{
    FM_CustomSlotsLeave(&slots, identity, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    (void)FM_CustomSlotsLiveReady(&slots, identity, invalidated, sizeof invalidated / sizeof invalidated[0]);
}

int FM_CustomSlotsXp4JournalAppend(void *store, unsigned int mode, const void *record)
{
    const int status = custom_bank_journal_append(store, mode, record);
    if (tracking_backup && status) journal_failed = true;
    return status;
}

int FM_CustomSlotsXp4JournalReadback(void *record, void *reply)
{
    const int status = custom_bank_journal_readback(record, reply);
    if (tracking_backup && status) journal_failed = true;
    return status;
}

static int copy_backup(unsigned int src, unsigned int dst, unsigned int mode, enum FM_CustomSlotNative *native)
{
    const bool outer = dst < BANKS && !tracking_backup;
    if (outer) {
        tracking_backup = true;
        journal_failed = false;
    }
    const int status = FM_CustomSlotsXp4CopyStock(src, dst, mode);
    /* The short request reports failure, but the native journal refresh
     * discards its own append and readback status. Observe both calls. */
    *native = status || (tracking_backup && journal_failed) ?
        FM_CUSTOM_SLOT_NATIVE_INDETERMINATE : FM_CUSTOM_SLOT_NATIVE_DONE;
    if (outer) tracking_backup = false;
    return status;
}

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

static unsigned int edit_save(enum FM_CustomSlotOrigin origin);
static unsigned int recall(unsigned int bank, enum FM_CustomSlotOrigin origin);

struct FM_CustomSlotResult FM_CustomSlots_providerCommand(struct FM_CustomSlots *service, void *context,
    const struct FM_CustomSlotCommand *request)
{
    (void)context;
    const unsigned int bank = request->bank;
    if (!bound) return (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_UNAVAILABLE};
    if (bank >= BANKS || service->depth)
        return (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_REJECTED};
    switch (request->kind) {
    case FM_CUSTOM_SLOT_SAVE_LIVE: {
        const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(service, (struct FM_CustomSlotMoment){
            .kind = FM_CUSTOM_SLOT_SAVE, .origin = FM_CUSTOM_SLOT_ORIGIN_COMMAND,
            .source = at(FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE), .destination = at(FM_CUSTOM_SLOT_BANK, bank),
        });
        enum FM_CustomSlotNative native;
        (void)copy_backup(STOCK_LIVE, bank, 0, &native);
        FM_CustomSlotsLeave(service, id, native, 0);
        return result(id, native);
    }
    case FM_CUSTOM_SLOT_RECALL_BANK:
        (void)recall(bank, FM_CUSTOM_SLOT_ORIGIN_COMMAND);
        return last;
    default:
        return (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_UNAVAILABLE};
    }
}

const unsigned int FM_CustomSlots_providerPhases[FM_CUSTOM_SLOT_KIND_COUNT] = {
    [FM_CUSTOM_SLOT_SAVE] = COPY_PHASES,
    [FM_CUSTOM_SLOT_RECALL] = COPY_PHASES | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY),
    [FM_CUSTOM_SLOT_RESET] = COPY_PHASES, [FM_CUSTOM_SLOT_EDIT_OPEN] = COPY_PHASES,
};

/* Labels, bank values and stamps are not read here. */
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

struct FM_CustomSlots *FM_CustomSlotsXp4(void)
{
    return &slots;
}

void FM_CustomSlotsXp4Bind(void (*notify)(const struct FM_CustomSlotMoment *), enum FM_CustomSlotBeside (*beside)(FM_CustomSlotIdentity),
    void (*before_recall)(bool leaving), void (*chosen)(unsigned int property), void (*selected_none)(void),
    void (*edited)(enum FM_CustomSlotsXp4EditPage step), void (*invalidate)(void))
{
    edit_page = edited;
    keep_base = before_recall;
    stock_chosen = chosen;
    emit_observed = notify;
    read_beside = beside;
    emit_none = selected_none;
    emit_changed = invalidate;
    bound = true;
}

static unsigned int edit_save(enum FM_CustomSlotOrigin origin)
{
    const unsigned int bank = custom_setting_slot;
    if (!bound || bank >= BANKS) return FM_CustomSlotsXp4SaveStock();
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_SAVE, .origin = origin,
        .source = at(FM_CUSTOM_SLOT_EDIT, bank), .destination = at(FM_CUSTOM_SLOT_BANK, bank),
    });
    copying = id;
    copied = FM_CUSTOM_SLOT_NATIVE_INDETERMINATE;
    const unsigned int status = FM_CustomSlotsXp4SaveStock();
    const enum FM_CustomSlotNative native = copied;
    copying = 0;
    FM_CustomSlotsLeave(&slots, id, native, 0);
    (void)result(id, native);
    return status;
}

unsigned int FM_CustomSlotsXp4SaveHook(void)
{
    return edit_save(FM_CUSTOM_SLOT_ORIGIN_EDIT);
}

static unsigned int recall(unsigned int bank, enum FM_CustomSlotOrigin origin)
{
    if (bank <= BANKS && keep_base) keep_base(custom_setting_held == BANKS);
    if (!bound || bank >= BANKS) {
        const unsigned int status = FM_CustomSlotsXp4RecallStock(bank);
        if (bank == BANKS && emit_none) emit_none();
        return status;
    }
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_RECALL, .origin = origin,
        .source = at(FM_CUSTOM_SLOT_BANK, bank), .destination = at(FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE),
    });
    const unsigned int status = FM_CustomSlotsXp4RecallStock(bank);
    recalling = true;
    finish_recall(id);
    recalling = false;
    (void)result(id, FM_CUSTOM_SLOT_NATIVE_DONE);
    return status;
}

/* When the Q menu was opened again before work ran, it holds BASE and the live settings are BASE's. */
void FM_CustomSlotsXp4WithinRecall(void (*work)(void))
{
    recalling = custom_setting_held < BANKS;
    work();
    recalling = false;
}

/* Every setp_apply_row ends by keeping its property for BASE, as a choice of the user's. Stock's own
 * recall applies no rows; the mods' part of one does, and those values are the bank's. So are the
 * values applied while the custom setting page holds its bank in the live settings. */
void FM_CustomSlotsXp4BaseHook(unsigned int operation, unsigned int property)
{
    if (operation == BASE_KEEP_ONE) {
        if (recalling || page_open) return;
        if (stock_chosen) stock_chosen(property);
    }
    FM_CustomSlotsXp4BaseStock(operation, property);
}

unsigned int FM_CustomSlotsXp4RecallHook(unsigned int bank)
{
    /* The only enrolled outer entry comes from the common selector. */
    return recall(bank, FM_CUSTOM_SLOT_ORIGIN_SELECTION);
}

unsigned int FM_CustomSlotsXp4EditHook(void)
{
    const unsigned int bank = custom_setting_slot;
    if (!bound || bank >= BANKS) return FM_CustomSlotsXp4EditStock();
    if (edit_page) edit_page(FM_CUSTOM_SLOTS_XP4_EDIT_OPENING);
    page_open = true;
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_EDIT_OPEN, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT,
        .source = at(FM_CUSTOM_SLOT_BANK, bank), .destination = at(FM_CUSTOM_SLOT_EDIT, bank),
    });
    const unsigned int status = FM_CustomSlotsXp4EditStock();
    FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    return status;
}

static void camera_settings(enum FM_CustomSlotsXp4EditPage step)
{
    if (page_open && edit_page) edit_page(step);
}

/* Stock's save, cancel and reset of the page all end here. */
void FM_CustomSlotsXp4RestoreHook(void)
{
    FM_CustomSlotsXp4RestoreStock();
    camera_settings(FM_CUSTOM_SLOTS_XP4_EDIT_CLOSED);
    page_open = false;
}

void FM_CustomSlotsXp4CurrentHook(void)
{
    FM_CustomSlotsXp4CurrentStock();
    camera_settings(FM_CUSTOM_SLOTS_XP4_EDIT_CURRENT);
}

int FM_CustomSlotsXp4CopyHook(unsigned int src, unsigned int dst, unsigned int mode, uintptr_t origin)
{
    /* X-T3's verified per-bank defaults and reset-all caller returns. */
    const bool reset = bound && mode == 1 && dst < BANKS &&
        (origin == (uintptr_t)custom_setting_reset_edit + 0x1c ||
         origin == (uintptr_t)custom_setting_reset_all + 0x38 ||
         origin == (uintptr_t)custom_setting_reset_all + 0x50);
    const FM_CustomSlotIdentity id = reset ? FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_RESET, .origin = FM_CUSTOM_SLOT_ORIGIN_DEFAULTS,
        .source = at(FM_CUSTOM_SLOT_DEFAULTS, FM_CUSTOM_SLOT_NONE), .destination = at(FM_CUSTOM_SLOT_BANK, dst),
    }) : 0;
    enum FM_CustomSlotNative native;
    const int status = copy_backup(src, dst, mode, &native);
    if (copying && mode == 0 && src == STOCK_LIVE && dst < BANKS)
        copied = native;
    if (id) FM_CustomSlotsLeave(&slots, id, native, 0);
    return status;
}
