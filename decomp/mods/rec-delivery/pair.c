#include "pair.h"
#include "settings.h"
#include "fm_menu_events.h"
#include "fm_critical_sections.h"
#include "fm_cardio_events.h"
#include "fm_cardio.h"
#include "fm_memory.h"
#include "fm_memory_plan.h"
#include "fm_qr_action.h"
#include "fm_rec_pairing.h"
#include "fm_work.h"
#include "fm_wifi_setup.h"
#include <string.h>

struct Pending {
    char code[192]; /* DMA buffers start on separate cache lines. */
    char check[192];
    struct FM_CardioJob job;
    struct FM_MemoryBlock memory;
    unsigned int length, epoch;
    int checking, claimed, forgetting;
    void (*complete)(int);
};
static struct Pending *pending;

/* Discovery never claims pairing: a read must not retire queued JPEGs. */
static struct Pending *lookup;
static FM_CriticalLock name_lock;
static char phone[sizeof ((struct FM_RecPairing *)0)->network];
static char password[sizeof ((struct FM_RecPairing *)0)->password];
static unsigned int phone_epoch;
static int known;

static void discover(void);
FM_WORK_DEFINE(read_profile, discover, FM_PHASE_OVERLAYS);

static void cache(unsigned int epoch, int loaded, const struct FM_RecPairing *profile)
{
    FM_CriticalToken token = FM_Critical_lock(&name_lock);
    memset(phone, 0, sizeof phone);
    memset(password, 0, sizeof password);
    phone_epoch = epoch;
    known = loaded;
    if (profile) {
        memcpy(phone, profile->network, sizeof phone);
        memcpy(password, profile->password, sizeof password);
    }
    FM_Critical_unlock(&name_lock, token);
    FM_MenuChanged_emit();
}

/* Snapshot only. Sampling presence here or in menu rendering can run
 * the storage watchdog and submit another request from inside a callback. */
static void invalidate_removed(void)
{
    if (phone_epoch != FM_Cardio_mediaEpochSeen()) {
        memset(phone, 0, sizeof phone);
        memset(password, 0, sizeof password);
        known = 0;
    }
}

static void media_changed(void)
{
    FM_CriticalToken token = FM_Critical_lock(&name_lock);
    invalidate_removed();
    int load = !known;
    FM_Critical_unlock(&name_lock, token);
    /* discover() asks the SD card driver itself. FM_cardState() samples the
     * stock card-detect key once at boot and moves only on a later insert or
     * removal, so it can miss an SD card that was in from power-on. */
    if (load) (void)FM_Work_schedule(&read_profile);
}
FM_ON(FM_CardChanged, media_changed);
FM_ON(FM_BootScreenOn, media_changed);

void FM_RecPair_observe(const struct FM_RecPairing *profile)
{
    cache(FM_Cardio_mediaEpochSeen(), 1, profile);
}

static void setup_field(const struct FM_WifiSetupField *field)
{
    FM_CriticalToken token = FM_Critical_lock(&name_lock);
    invalidate_removed();
    FM_WifiSetup_offer(field, phone, password);
    FM_Critical_unlock(&name_lock, token);
}
FM_ON(FM_WifiSetupField, setup_field);

int FM_RecDelivery_phoneName(char *out, size_t capacity)
{
    FM_CriticalToken token = FM_Critical_lock(&name_lock);
    invalidate_removed();
    int paired = phone[0] != 0;
    int load = !known;
    if (out && capacity) {
        size_t n = strlen(phone);
        if (n >= capacity) {
            n = capacity - 1;
            while (n && ((unsigned char)phone[n] & 0xc0) == 0x80) --n;
        }
        memcpy(out, phone, n);
        out[n] = 0;
    }
    FM_Critical_unlock(&name_lock, token);
    if (load) (void)FM_Work_schedule(&read_profile);
    return paired;
}

int FM_RecPair_saving(void)
{
    return (pending && pending->job.state == FM_CARDIO_BUSY) ||
           (lookup && lookup->job.state == FM_CARDIO_BUSY);
}

static struct Pending *allocate(void)
{
    /* A profile lookup and a pairing change can each hold one, from the
     * request to its SD card job's completion. */
    FM_MEMORY_PLAN(request, "rec-delivery/pairing", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "",
                   FM_PLAN_DEVICE, sizeof(struct Pending), 64, 2);
    struct FM_MemoryBlock block = FM_PLAN_RESERVE_SESSION(request, sizeof(struct Pending), FM_MEMORY_DEVICE);
    struct Pending *p = block.address;
    if (p) {
        memset(p, 0, sizeof *p);
        p->memory = block;
        p->epoch = FM_Cardio_mediaEpochSeen();
    }
    return p;
}

static void clear(struct Pending **slot)
{
    struct FM_MemoryBlock memory = (*slot)->memory;
    *slot = 0;
    memset(memory.address, 0, sizeof(struct Pending));
    FM_Memory_release(memory);
}

static void wipe(struct FM_RecPairing *decoded)
{
    for (unsigned int i = 0; i < sizeof *decoded; ++i) ((volatile unsigned char *)decoded)[i] = 0;
}

static void remember(struct Pending *p)
{
    struct FM_RecPairing decoded;
    int valid = FM_RecPairing_decode(&decoded, p->check, p->job.length);
    cache(p->epoch, 1, valid ? &decoded : 0);
    wipe(&decoded);
    if (valid) FM_RecDelivery_phoneLoaded();
}

static void discover(void)
{
    struct Pending *p = lookup;
    if (p) {
        (void)FM_Cardio_busy();
        if (p->job.state == FM_CARDIO_BUSY || FM_Cardio_transferPending()) {
            (void)FM_Work_scheduleAfter(&read_profile, 500);
            return;
        }
        if (p->epoch == FM_Cardio_mediaEpoch()) {
            if (p->job.state == FM_CARDIO_DONE) remember(p);
            else if (p->job.status == 6) cache(p->epoch, 1, 0); /* EXR II missing entry */
        }
        clear(&lookup);
        return;
    }
    if (pending || !FM_Cardio_ready()) return;
    unsigned int epoch = FM_Cardio_mediaEpochSeen();
    FM_CriticalToken token = FM_Critical_lock(&name_lock);
    int loaded = known && phone_epoch == epoch;
    FM_Critical_unlock(&name_lock, token);
    if (loaded) return;
    if (FM_Cardio_busy() || FM_Cardio_stockBusy() || FM_Cardio_transferPending()) {
        (void)FM_Work_scheduleAfter(&read_profile, 500);
        return;
    }
    lookup = allocate();
    if (!lookup) return;
    if (FM_Work_scheduleAfter(&read_profile, 41000) < 0 ||
        FM_Cardio_read(&lookup->job, "FUJIMOD", "RECEIVE.BIN", lookup->check, sizeof lookup->check)) {
        FM_Work_cancel(&read_profile);
        clear(&lookup);
    }
}

static void save(void);
FM_WORK_DEFINE(write_profile, save, FM_PHASE_OVERLAYS);

void FM_RecPair_ready(void)
{
    if (pending && (pending->complete || pending->forgetting) && !pending->claimed)
        (void)FM_Work_schedule(&write_profile);
}

static void finish(int ok)
{
    void (*complete)(int) = pending->complete;
    if (ok && pending->forgetting) cache(pending->epoch, 1, 0);
    else if (ok) remember(pending);
    else cache(pending->epoch, 0, 0); /* A failed write may have truncated the profile. */
    clear(&pending);
    FM_RecDelivery_releasePairing();
    if (complete) complete(ok);
}

static int same_media(struct FM_CardioJob *job)
{
    return job == &pending->job && FM_Cardio_mediaEpochSeen() == pending->epoch;
}

static void save(void)
{
    struct Pending *p = pending;
    if (!p || (!p->complete && !p->forgetting)) return;
    if (!p->claimed) {
        int status = FM_RecDelivery_claimPairing();
        if (!status) return; /* network worker signals when quiescent */
        if (status < 0) {
            void (*complete)(int) = p->complete;
            clear(&pending);
            if (complete) complete(0);
            return;
        }
        p->claimed = 1;
    }
    int busy = FM_Cardio_busy();
    if (p->job.state == FM_CARDIO_BUSY || FM_Cardio_transferPending()) {
        (void)FM_Work_scheduleAfter(&write_profile, 500);
        return;
    }
    if (p->epoch != FM_Cardio_mediaEpoch() || p->job.state == FM_CARDIO_FAILED) {
        finish(0);
        return;
    }
    if (p->checking) {
        finish(p->job.state == FM_CARDIO_DONE && p->job.length == (int)p->length &&
               !memcmp(p->code, p->check, p->length));
        return;
    }
    if (busy || lookup || FM_Cardio_stockBusy()) {
        (void)FM_Work_scheduleAfter(&write_profile, 500);
        return;
    }
    int result;
    if (FM_Work_scheduleAfter(&write_profile, 41000) < 0) {
        finish(0);
        return;
    }
    if (p->job.state == FM_CARDIO_IDLE) {
        result = FM_Cardio_writeChecked(&p->job, FM_CardioEpochMedium(p->epoch), "FUJIMOD", "RECEIVE.BIN",
                                           p->code, p->length, same_media, 0);
    } else {
        p->checking = 1;
        result = FM_Cardio_read(&p->job, "FUJIMOD", "RECEIVE.BIN", p->check, sizeof p->check);
    }
    if (result) {
        FM_Work_cancel(&write_profile);
        finish(0);
    }
}

static void completed(const struct FM_CardJobCompleted *event)
{
    if (lookup && event->job == &lookup->job)
        (void)FM_Work_scheduleAfter(&read_profile, 0);
    if (pending && event->job == &pending->job)
        (void)FM_Work_scheduleAfter(&write_profile, 0);
}
FM_ON(FM_CardJobCompleted, completed);

void FM_RecDelivery_forgetPhone(void)
{
    if (pending) return;
    unsigned int epoch = FM_Cardio_mediaEpochSeen();
    FM_CriticalToken token = FM_Critical_lock(&name_lock);
    int paired = phone_epoch == epoch && phone[0];
    FM_Critical_unlock(&name_lock, token);
    if (!paired) return;
    pending = allocate();
    if (!pending) return;
    /* Overwrite every possible invitation byte with zeros. Verify the
     * entire invalid profile before publishing the unpaired state. */
    pending->length = FM_REC_PAIRING_MAX;
    pending->forgetting = 1;
    if (pending->epoch != epoch || FM_Work_schedule(&write_profile) < 0) clear(&pending);
}

static void decide(int approved, void (*complete)(int))
{
    if (!approved) { clear(&pending); return; }
    pending->complete = complete;
    if (FM_Work_schedule(&write_profile) < 0) {
        clear(&pending);
        complete(0);
        return;
    }
}

static void invitation(const struct FM_QrActionOffered *offer)
{
    struct FM_RecPairing decoded;
    if (pending || offer->action->decide ||
        !FM_RecPairing_decode(&decoded, offer->code, offer->length)) return;
    pending = allocate();
    if (pending) {
        pending->length = offer->length;
        memcpy(pending->code, offer->code, offer->length);
        *offer->action = (struct FM_QrAction){
            .title = "PAIR WITH COMPANION?",
            .message = "REPLACES ANY PAIRED PHONE",
            .accept = "PAIR", .success = "COMPANION PAIRED", .failure = "PAIRING FAILED",
            .decide = decide,
        };
        memcpy(offer->action->detail, decoded.network, sizeof decoded.network);
    }
    wipe(&decoded);
}
FM_ON(FM_QrActionOffered, invitation);
