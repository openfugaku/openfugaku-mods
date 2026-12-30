/* Settings owns durable writes. The legacy image is read only on an
 * identified mount and stays intact while the replacement is pending; a body
 * that never had it builds without the import (FM_CUSTOM_EXTRA_LEGACY_IMPORT 0). */
#include "x70mod.h"
#include "fm_cardio.h"
#include "fm_cardio_events.h"
#include "fm_custom_extra.h"
#include "fm_custom_extra_bank.h"
#include "fm_custom_extra_base.h"
#include "fm_custom_extra_records.h"
#include "fm_custom_slots_xp4.h"
#include "fm_custom_slots_platform.h"
#include "fm_menu_events.h"
#include "fm_work.h"
#include "x70_settings.h"

#include <string.h>

#define LEGACY_FOLDER "FUJIMOD"
#define LEGACY_NAME "CSLOTS.BIN"
#define RETRY_MS 500

static const struct FM_CustomExtra *registered[FM_CUSTOM_EXTRAS_MAX];
static unsigned int registered_count;
/* Bank documents, first touched when the settings file starts at late start or on a CUSTOM SETTING
 * save, edit or recall: a retained bulk region takes them (the X-T3's). */
static struct FM_CustomExtraDocument document X70_DATA_REGION_LATE(custom_extra_document);
static struct FM_CustomExtraDocument edits X70_DATA_REGION_LATE(custom_extra_edits);
static struct FM_CustomExtraDocument queued X70_DATA_REGION_LATE(custom_extra_queued);
static struct FM_CustomExtraDocument writing X70_DATA_REGION_LATE(custom_extra_writing);
static struct FM_CustomExtraDocument parsed X70_DATA_REGION_LATE(custom_extra_parsed);
static struct FM_CustomExtraStage stage;
static struct FM_CustomExtraBank sample;
static FM_CardioMedium bound, stage_medium;
static uint32_t revision, requested;
static volatile unsigned int state_lock;
static enum FM_CustomSlotBeside beside;
static FM_CustomSlotIdentity reported;
static struct FM_NativeSettingsTicket ticket;
static struct x70_settings_file settings;
#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
static struct FM_CustomExtraDocument imported X70_DATA_REGION_LATE(custom_extra_imported);
static FM_CardioMedium legacy_medium;
static bool checked_legacy;
static X70_SHARED struct FM_CardioJob import_job;
static unsigned char legacy_bytes[FM_CUSTOM_EXTRA_LEGACY_BYTES + 1] __attribute__((aligned(64)));
#else
enum { legacy_medium = 0 };
#endif

FM_EVENT_DEFINE(FM_CustomSettingRecalled);
FM_EVENT(FM_CustomSlotMoment, FM_EVENT_TASK, "native bank copy context", 0, 512);
FM_EVENT_DEFINE(FM_CustomSlotMoment);

/* The UI and the settings/work task share short, bounded snapshot updates.
 * Calls into settings and cardio are made after releasing this lock. */
static unsigned long lock_state(void)
{
    unsigned long interrupts;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(interrupts) :: "memory");
    while (__sync_lock_test_and_set(&state_lock, 1)) {}
    return interrupts;
}

static void unlock_state(unsigned long interrupts)
{
    __sync_lock_release(&state_lock);
    __asm__ volatile("msr cpsr_c, %0" :: "r"(interrupts) : "memory");
}

static void bind_locked(FM_CardioMedium medium)
{
    if (bound == medium) return;
    bound = medium;
    memset(&document, 0, sizeof document);
    memset(&edits, 0, sizeof edits);
    stage.identity = 0;
#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
    checked_legacy = false;
#endif
    revision = requested = 0;
    beside = FM_CUSTOM_SLOT_BESIDE_NONE;
    reported = 0;
}

void FM_CustomExtras_register(const struct FM_CustomExtra *extra)
{
    if (registered_count < FM_CUSTOM_EXTRAS_MAX) registered[registered_count++] = extra;
}

static uint32_t hash_of(const char *key)
{
    uint32_t h = UINT32_C(2166136261);
    while (*key) h = (h ^ (unsigned char)*key++) * UINT32_C(16777619);
    return h ? h : 1;
}

static void run(void);
FM_WORK_DEFINE(legacy_work, run, FM_PHASE_MAIN);
static void wake(unsigned int delay)
{
    (void)FM_Work_scheduleAfter(&legacy_work, delay);
}

static int decode(const char *text, int length)
{
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    int status;
    if (!medium) return -22;
    status = FM_CustomExtraDecode(text, length, &parsed);
    if (status == -16) return -16;
    if (status < 0) return -22;
    if (FM_CardioCheckMedium(medium) != FM_CARDIO_MEDIUM_OK) return -16;
    const unsigned long interrupts = lock_state();
    bind_locked(medium);
    const bool okay = FM_CustomExtraOverlay(&parsed, &edits);
    if (okay) document = parsed;
    unlock_state(interrupts);
    return okay ? 0 : -22;
}

static void capture(void *destination)
{
    const unsigned long interrupts = lock_state();
    *(struct FM_CustomExtraDocument *)destination = document;
    unlock_state(interrupts);
}

static int encode(const void *snapshot, struct x70_json_writer *writer)
{
    return FM_CustomExtraEncode(snapshot, writer);
}

static const struct FM_NativeSettingsCapture capture_port = {
    .queued = &queued, .writing = &writing, .size = sizeof document, .capture = capture, .encode = encode,
};

static void loaded(int status)
{
    if (status >= 0) wake(1);
}
static struct x70_settings_file settings = X70_SETTINGS_SECTION("custom_slot_extras", decode, 0,
    0, 0, loaded, .merge_pending = decode, .capture = &capture_port);

#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
static void finish_legacy(FM_CardioMedium medium)
{
    if (legacy_medium != medium || import_job.state != FM_CARDIO_DONE ||
        !FM_CustomExtraImport(legacy_bytes, (size_t)import_job.length, &imported) ||
        FM_CardioCheckMedium(medium) != FM_CARDIO_MEDIUM_OK) return;
    const unsigned long interrupts = lock_state();
    if (bound == medium && !document.imported && FM_CustomExtraOverlay(&imported, &document)) {
        document = imported;
        edits = imported;
        ++revision;
        beside = FM_CUSTOM_SLOT_BESIDE_PENDING;
    }
    unlock_state(interrupts);
}
#endif

static void run(void)
{
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    unsigned long interrupts = lock_state();
    bind_locked(medium);
    unlock_state(interrupts);
#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
    if (legacy_medium && import_job.state != FM_CARDIO_BUSY) {
        finish_legacy(medium);
        legacy_medium = 0;
    }
#endif

    struct FM_NativeSettingsStamp loaded_stamp;
    if (!medium || !FM_NativeSettingsReadStamp(&settings, &loaded_stamp) || loaded_stamp.medium != medium) return;
    if (ticket.owner) {
        const struct FM_SettingsTicketResult result = FM_NativeSettingsAskTicket(&ticket);
        if (result.state == FM_SETTINGS_SAVE_PENDING) return;
        interrupts = lock_state();
        if (result.medium == bound) {
            if (result.state == FM_SETTINGS_SAVE_SAVED) {
                if (revision == requested) {
                    memset(&edits, 0, sizeof edits);
                    beside = FM_CUSTOM_SLOT_BESIDE_SAVED;
                }
            } else {
                requested = revision - 1;
                beside = FM_CUSTOM_SLOT_BESIDE_FAILED;
            }
        }
        unlock_state(interrupts);
        FM_NativeSettingsReleaseTicket(&ticket);
    }

    interrupts = lock_state();
#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
    const bool should_import = !legacy_medium && !document.imported && !checked_legacy;
#endif
    const uint32_t pending_revision = revision;
    const bool dirty = requested != pending_revision;
    unlock_state(interrupts);
#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
    if (should_import) {
        if (FM_Cardio_busy() || FM_CardioCheckMedium(medium) != FM_CARDIO_MEDIUM_OK) {
            wake(RETRY_MS);
            return;
        }
        legacy_medium = medium;
        if (FM_Cardio_read(&import_job, LEGACY_FOLDER, LEGACY_NAME, (char *)legacy_bytes, sizeof legacy_bytes)) {
            legacy_medium = 0;
            wake(RETRY_MS);
            return;
        }
        interrupts = lock_state();
        if (bound == medium) checked_legacy = true;
        unlock_state(interrupts);
        if (import_job.state != FM_CARDIO_BUSY) wake(1);
        return;
    }
#endif
    if (legacy_medium || !dirty) return;
    if (FM_NativeSettingsRequestSaveOn(&settings, medium, &ticket)) {
        interrupts = lock_state();
        if (bound == medium) {
            requested = pending_revision;
            beside = FM_CUSTOM_SLOT_BESIDE_PENDING;
        }
        unlock_state(interrupts);
    } else wake(RETRY_MS);
}

#if FM_CUSTOM_EXTRA_LEGACY_IMPORT
static void job_completed(const struct FM_CardJobCompleted *event)
{
    if (legacy_medium && (!event->job || event->job == &import_job)) wake(1);
}
FM_ON(FM_CardJobCompleted, job_completed);
#endif

static void save_completed(const struct FM_SettingsSaved *event)
{
    if (event->file == &settings) wake(1);
}
FM_ON(FM_SettingsSaved, save_completed);

static void stage_bank(const struct FM_CustomSlotMoment *moment, FM_CardioMedium medium)
{
    sample.count = 0;
    for (unsigned int i = 0; i < registered_count; ++i) {
        const struct FM_CustomExtra *extra = registered[i];
        const int value = moment->kind == FM_CUSTOM_SLOT_RESET ? extra->fallback : FM_CustomExtraRead(extra);
        (void)FM_CustomExtraPut(&sample, (struct FM_CustomExtraRecord){.hash = hash_of(extra->key), .value = value});
    }
    const unsigned long interrupts = lock_state();
    bind_locked(medium);
    stage_medium = bound;
    FM_CustomExtraStage(&stage, moment->identity, moment->destination.bank, &sample);
    unlock_state(interrupts);
}

static void finish_save(const struct FM_CustomSlotMoment *moment, FM_CardioMedium medium)
{
    const unsigned long interrupts = lock_state();
    const bool staged = stage.identity == moment->identity;
    const bool saved = medium && stage_medium == medium && bound == medium &&
        FM_CustomExtraFinish(&stage, moment->identity, moment->native, moment->stamp, &document, &edits);
    reported = moment->identity;
    if (saved) {
        ++revision;
        beside = FM_CUSTOM_SLOT_BESIDE_PENDING;
    } else {
        if (staged) stage.identity = 0;
        beside = staged && registered_count && moment->native == FM_CUSTOM_SLOT_NATIVE_DONE ?
            FM_CUSTOM_SLOT_BESIDE_FAILED : FM_CUSTOM_SLOT_BESIDE_NONE;
    }
    unlock_state(interrupts);
    if (saved) wake(1);
}

/* The provider follows stock's custom setting page (edit_page), so it says when to keep the live
 * values the page replaces; without it they are kept when an edit open reaches the bank's values. */
static bool page_followed;

/* A cancelled edit, a save of the settings from before the page and a reset put back the live extras
 * from before stock's edit load: the one snapshot FM_CustomExtraEditOpening took. */
void FM_CustomExtrasRestoreEditOpening(void)
{
    FM_CustomExtraEditReturn(registered, registered_count);
}

static void apply_bank(const struct FM_CustomSlotMoment *moment, FM_CardioMedium medium)
{
    const unsigned int bank = moment->source.bank;
    if (bank >= FM_CUSTOM_EXTRA_BANKS) return;
    if (moment->kind == FM_CUSTOM_SLOT_EDIT_OPEN && !page_followed)
        FM_CustomExtraEditOpening(registered, registered_count);
    bool applied = false;
    bool withheld = false;
    for (unsigned int i = 0; i < registered_count; ++i) {
        const struct FM_CustomExtra *extra = registered[i];
        const unsigned long interrupts = lock_state();
        const struct FM_CustomExtraRecord *record = medium && bound == medium ?
            FM_CustomExtraFind(&document.banks[bank], hash_of(extra->key)) : NULL;
        /* X-T3 stock can leave its journal unchanged on a successful save.
         * Keep the established per-bank association for unstamped records. */
        const bool legacy = moment->stamp == FM_CUSTOM_SLOT_NO_STAMP &&
            (!record || record->stamp == FM_CUSTOM_SLOT_NO_STAMP);
        const bool match = FM_CustomExtraMatches(record, moment->stamp);
        const int value = record && (legacy || match) ? record->value : extra->fallback;
        if (record && !legacy && !match) withheld = true;
        unlock_state(interrupts);
        if ((legacy || match) && FM_CustomSlotsCurrent(FM_CustomSlotsXp4(), moment->identity)) {
            FM_CustomExtraWrite(extra, value);
            applied = true;
        }
    }
    if (withheld) {
        const unsigned long interrupts = lock_state();
        reported = moment->identity;
        beside = FM_CUSTOM_SLOT_BESIDE_WITHHELD;
        unlock_state(interrupts);
    }
    if (applied) {
        const enum FM_SettingId all = FM_Setting_None;
        (void)FM_CustomSlotsPublish(FM_CustomSlotsXp4(), moment->identity, &all, 1);
    }
}

static enum FM_CustomSlotDisposition transfer(void *context, const struct FM_CustomSlotMoment *moment,
    struct FM_CustomSlotReceipt receipt)
{
    (void)context;
    (void)receipt;
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    if (moment->kind == FM_CUSTOM_SLOT_SAVE || moment->kind == FM_CUSTOM_SLOT_RESET) {
        if (moment->phase == FM_CUSTOM_SLOT_BEFORE) stage_bank(moment, medium);
        if (moment->phase == FM_CUSTOM_SLOT_COPIED) finish_save(moment, medium);
    } else apply_bank(moment, medium);
    return FM_CUSTOM_SLOT_COMPLETE;
}

static void keep_base(bool leaving)
{
    FM_CustomExtraBaseKeep(registered, registered_count, leaving);
}

static void stock_chosen(unsigned int property)
{
    FM_CustomExtraBaseChosen(registered, registered_count, property);
}

static void edit_page(enum FM_CustomSlotsXp4EditPage step)
{
    page_followed = true;
    if (step == FM_CUSTOM_SLOTS_XP4_EDIT_OPENING) {
        FM_CustomExtraEditOpening(registered, registered_count);
        return;
    }
    FM_CustomExtraEditReturn(registered, registered_count);
    FM_MenuChanged_emit();
}

bool FM_CustomExtras_finishRecall(int slot, void (*work)(void))
{
    return FM_CustomExtraBaseFinish(registered, registered_count, slot, work);
}

static enum FM_CustomSlotDisposition after_recall(void *context, const struct FM_CustomSlotMoment *moment,
    struct FM_CustomSlotReceipt receipt)
{
    (void)context;
    (void)receipt;
    const struct FM_CustomSettingRecalled event = {
        moment->source.kind == FM_CUSTOM_SLOT_BANK ? moment->source.bank : FM_CUSTOM_EXTRA_BANKS,
    };
    FM_CustomSettingRecalled_emit(&event);
    FM_CustomExtraBaseRecalled(registered, registered_count, event.slot);
    return FM_CUSTOM_SLOT_COMPLETE;
}

/* Separate declarations let copied saves stage/finish on the stock task
 * and let recall observers follow completion of the live restore. */
static const struct FM_CustomSlotSubscriber observers[] = {
    {.name = "bank-extras-save", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_SAVE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_RESET),
        .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED), .notify = transfer},
    {.name = "bank-extras-edit", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_EDIT_OPEN),
        .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED), .notify = transfer},
    {.name = "bank-extras-recall", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_RECALL),
        .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY), .notify = transfer},
    {.name = "bank-recalled", .after = "bank-extras-recall", .kinds = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_RECALL),
        .phases = FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY), .notify = after_recall},
};

enum FM_CustomSlotBeside FM_CustomExtrasBeside(FM_CustomSlotIdentity identity)
{
    const unsigned long interrupts = lock_state();
    const enum FM_CustomSlotBeside result = reported == identity ? beside : FM_CUSTOM_SLOT_BESIDE_NONE;
    unlock_state(interrupts);
    return result;
}

bool FM_CustomExtrasReassociate(FM_CustomSlotBank bank, const char *key, FM_CustomSlotStamp verified)
{
    if (bank >= FM_CUSTOM_EXTRA_BANKS || !key) return false;
    const FM_CustomSlotStamp native = FM_CustomSlotsStamp(FM_CustomSlotsXp4(), bank);
    const FM_CardioMedium medium = FM_CardioCurrentMedium();
    const unsigned long interrupts = lock_state();
    const bool associated = medium && bound == medium && FM_CustomExtraAssociate(&document.banks[bank],
        &edits.banks[bank], hash_of(key), native, verified);
    if (associated) {
        ++revision;
        beside = FM_CUSTOM_SLOT_BESIDE_PENDING;
    }
    unlock_state(interrupts);
    if (associated) wake(1);
    return associated;
}

static void observed(const struct FM_CustomSlotMoment *moment)
{
    FM_CustomSlotMoment_emit(moment);
}

static void selected_none(void)
{
    const struct FM_CustomSettingRecalled event = {FM_CUSTOM_EXTRA_BANKS};
    if (FM_CustomExtraBaseReturn(registered, registered_count)) FM_MenuChanged_emit();
    FM_CustomSettingRecalled_emit(&event);
}

static void boot(void)
{
    struct FM_CustomSlots *slots = FM_CustomSlotsXp4();
    if (FM_CustomSlotsInit(slots, NULL, observers, sizeof observers / sizeof observers[0], NULL))
        FM_CustomSlotsXp4Bind(observed, FM_CustomExtrasBeside, keep_base, stock_chosen, selected_none, edit_page,
            FM_MenuChanged_emit);
    (void)x70_settings_start(&settings, 300);
}
FM_ON(FM_BootScreenOn, boot);
