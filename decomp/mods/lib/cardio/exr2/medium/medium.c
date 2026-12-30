/* Which SD card is mounted, decided once for every mount (README.md, "The
 * medium"). Stock closes storage for a sleep and for USB, and mounts it again
 * without comparing anything. */
#include "../../include/fm_cardio_provider.h"
#include "../include/fm_cardio_exr2.h"
#include "../../include/fm_cardio_pace.h"
#include "x70mod.h"
#include "fm_camera_state.h"
#include "fm_work.h"
#include "medium.h"
#include "cardio_exr2_medium_target.generated.h"
#include "rules.h"

#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))
#define STOCK_RETRY_MS 50u              /* no stock event marks the end of its file work */
#define STAMP_QUIET_MS 300u             /* after the last job: loaders and savers go first */

/* The SD driver's copy of the CMD2 answer (sdhc_initialize_card). */
#define SD_CARD_IDENTITY (*(const struct FM_CardioIdentity *)CARDIO_EXR2_MEDIUM_SD_CARD_IDENTITY_ADDRESS)

/* Bits 0-2 hold the phase, the rest counts changes, so that work started for
 * one mount never settles another. The storage, key scanner and timer tasks
 * all advance it. The SD card is usable in SETTLED only: stock's device word
 * already names it while stock is still opening storage. */
enum phase {
    EMPTY,              /* storage closed; the next SD card is a new medium */
    CLOSED,             /* storage closed; the next one is compared */
    UNDECIDED,          /* storage open, being compared */
    SETTLED,
    TAKEN_OUT,          /* the contact opened, and stock still has that SD card's storage open */
};
X70_SHARED static volatile unsigned int phase_word;
X70_SHARED static volatile unsigned int opening_word;   /* phase_word when stock began to open storage */
#define PHASE(word) ((enum phase)((word) & 7u))

X70_SHARED static struct FM_CardioIdentity identity;    /* of the medium in force */
X70_SHARED static struct FM_CardioFolder *volatile folders;

/* The one job, for listings and for the content of a file of ours. */
X70_SHARED static struct FM_CardioJob job;
X70_SHARED static struct FM_CardioStamp stamp;
X70_SHARED static char part[FM_CARDIO_CONTENT_PART] __attribute__((aligned(32)));
static struct FM_CardioContentScan scan;
static struct FM_CardioFolder *current;
static unsigned int working_on, listed_writes;
static int part_bytes;                  /* asked for */
static bool issued;                     /* the job ran, and its result was not taken yet */
static enum { IDLE, LISTING, READING, CLOSING } step;
static bool changed;

static void run(void);
FM_WORK_DEFINE(medium_work, run, FM_PHASE_MAIN);

static bool turn(unsigned int word, enum phase to)
{
    return __sync_bool_compare_and_swap(&phase_word, word, ((word & ~7u) + 8u) | to);
}

bool FM_CardioMedium_decided(void)
{
    return PHASE(phase_word) == SETTLED;
}

int FM_CardioProvider_inspects(const struct FM_CardioJob *candidate)
{
    return candidate == &job && PHASE(phase_word) == UNDECIDED && FM_CardioExr2_selected();
}

/* A new medium: this SD card, with nothing known of its files yet. */
static void adopt(void)
{
    struct FM_CardioFolder *f;
    identity = SD_CARD_IDENTITY;
    for (f = folders; f; f = f->next) {
        f->writes++;
        f->stamp = FM_CARDIO_STAMP_UNKNOWN;
        f->unproven = false;
    }
}

void FM_CardioMedium_removed(void)
{
    unsigned int word;
    do word = phase_word;
    while (!turn(word, PHASE(word) == EMPTY || PHASE(word) == CLOSED ? EMPTY : TAKEN_OUT));
    FM_CardioQueue_removed();
}

void FM_CardioMedium_closed(void)
{
    unsigned int word;
    do word = phase_word;
    while (!turn(word, PHASE(word) == EMPTY || PHASE(word) == TAKEN_OUT ? EMPTY : CLOSED));
    FM_CardioQueue_storageClosed();
}

void FM_CardioMedium_opening(void)
{
    FM_CardioMedium_closed();
    opening_word = phase_word;
}

/* An SD card that is put in while storage is still open, or being opened, is
 * not usable: stock's file system and the identity in RAM are of the one that
 * was taken out. Only stock's next opening reads them from this one. */
bool FM_CardioMedium_mounted(void)
{
    unsigned int word;
    do {
        word = phase_word;
        if (PHASE(word) == EMPTY) {
            if (word != opening_word) {         /* taken out since */
                if (turn(word, TAKEN_OUT)) return false;
                continue;
            }
            adopt();
            if (turn(word, SETTLED)) return true;
            continue;
        }
        if (PHASE(word) == TAKEN_OUT) return false;
        if (turn(word, UNDECIDED)) break;
    } while (1);
    (void)FM_Work_schedule(&medium_work);
    return false;
}

void FM_CardioProvider_watchFolder(struct FM_CardioFolder *folder)
{
    struct FM_CardioFolder *f;
    for (f = folders; f; f = f->next)
        if (f == folder) return;
    folder->stamp = FM_CARDIO_STAMP_UNKNOWN;
    do folder->next = folders;
    while (!__sync_bool_compare_and_swap(&folders, folder->next, folder));
}

/* A photo goes first: a listing stops between two entries and starts again
 * once stock is idle. */
static bool camera_quiet(void)
{
    const int mode = FM_CameraState_mode();
    return mode == FM_CAMERA_STATE_REC ? FM_CameraState_recIdle() : FM_CameraState_normalMode(mode);
}

static int visit(const char *name, unsigned int bytes, unsigned int written)
{
    FM_CardioStamp_add(&stamp, name, bytes, written);
    return !camera_quiet();
}

/* The owners hear it before the SD card can be used, so none of them works
 * from the old state in between. */
static void settle(unsigned int word)
{
    struct FM_CardioFolder *f;
    if (changed) {
        adopt();
        FM_CardioQueue_removed();
    }
    for (f = folders; f; f = f->next)
        if (f->unproven) {
            f->unproven = false;
            f->read_again(f);
        }
    if (turn(word, SETTLED)) FM_CardioMedium_ready();
}

/* The listed file is not as it was, or was not listed since our last write.
 * If our own write explains that, the file's content says so. The job is its
 * owner's and may change at any time: ask once for each decision. */
static const struct FM_CardioFileContent *expected_content(bool *cut_off)
{
    const struct FM_CardioFileContent *own = current->content;
    *cut_off = false;
    if (!own || stamp.files > 1) return 0;
    const int state = READ(own->job->state);
    if (state == FM_CARDIO_FAILED) {
        *cut_off = READ(own->job->status) == FM_CARDIO_INTERRUPTED;
        return *cut_off ? own : 0;
    }
    return state == FM_CARDIO_DONE && current->stamp != FM_CARDIO_STAMP_KNOWN ? own : 0;
}

static void keep_stamp(void)
{
    current->files = stamp.files;
    current->sum = stamp.sum;
    __sync_synchronize();
    if (current->writes == listed_writes)
        current->stamp = stamp.timeless ? FM_CARDIO_STAMP_UNREADABLE : FM_CARDIO_STAMP_KNOWN;
}

static void next_folder(void)
{
    keep_stamp();
    current = current->next;
}

/* It is the same SD card, but nothing tells whether this folder is as its
 * owner read it: the camera slept before we could list it. That is no
 * evidence of a change. Its owner reads it again, and this list counts now. */
static void unproven_folder(bool listed)
{
    current->unproven = true;
    if (!listed) stamp.timeless = true;
    next_folder();
}

static void take_listing(bool deciding)
{
    const bool listed = job.state == FM_CARDIO_DONE;       /* also with no such folder or file */
    bool cut_off;
    if (job.status == FM_CARDIO_CANCELED) return;     /* a photo: list it again */
    if (!deciding) {
        if (listed) keep_stamp();
        else current->stamp = FM_CARDIO_STAMP_UNREADABLE;
    } else if (listed && FM_CardioStamp_matches(&stamp, current)) {
        current = current->next;
    } else if (listed && expected_content(&cut_off)) {
        if (stamp.bytes) {
            scan = (struct FM_CardioContentScan){0};
            step = READING;
        } else if (cut_off) next_folder();              /* empty: cut off at its start */
        else changed = true;
    } else if (listed && current->stamp == FM_CARDIO_STAMP_KNOWN) changed = true;
    else unproven_folder(listed);
}

static void take_result(bool deciding)
{
    const int finished = step;
    step = IDLE;
    if (finished == LISTING) take_listing(deciding);
    if (finished != READING) return;
    bool cut_off;
    const struct FM_CardioFileContent *own = expected_content(&cut_off);
    if (!own || job.state != FM_CARDIO_DONE || job.length != part_bytes) unproven_folder(true);
    else if (!FM_CardioContent_accepts(&scan, own, part, (unsigned int)job.length)) changed = true;
    else if (scan.offset < stamp.bytes) step = READING;
    else next_folder();
    if (step == IDLE && FM_Cardio_streamOpen(&job)) step = CLOSING;
}

static bool start(void)
{
    if (step == CLOSING) return FM_Cardio_streamClose(&job) == 0;
    if (step == READING) {
        const unsigned int left = stamp.bytes - scan.offset;
        part_bytes = (int)(left < sizeof part ? left : sizeof part);
        const int final = (unsigned int)part_bytes == left;
        return (scan.offset ? FM_Cardio_streamRead(&job, part, part_bytes, final) :
                FM_Cardio_streamReadStart(&job, current->folder, current->pattern, part, part_bytes, 0, final)) == 0;
    }
    memset(&stamp, 0, sizeof stamp);
    listed_writes = current->writes;
    step = LISTING;
    if (FM_CardioExr2_listVisit(&job, current->folder, current->pattern, visit) == 0) return true;
    step = IDLE;
    return false;
}

static void run(void)
{
    const unsigned int word = phase_word;
    const bool deciding = PHASE(word) == UNDECIDED;
    if (job.state == FM_CARDIO_BUSY) return;       /* its completion comes back here */
    if (working_on != word) {
        working_on = word;
        step = IDLE;
        job.handle = 0;                             /* ended with its storage session */
        changed = deciding && !FM_CardioIdentity_same(&identity, &SD_CARD_IDENTITY);
        current = folders;
    } else if (issued) take_result(deciding);
    issued = false;
    if (deciding) {
        if (step == IDLE && (changed || !current)) { settle(word); return; }
    } else {
        if (PHASE(word) != SETTLED) return;
        for (current = folders; current && current->stamp != FM_CARDIO_STAMP_UNKNOWN; current = current->next);
        if (!current) return;
        if (FM_cardioPaceStatus.state == FM_CARDIO_PACE_RUNNING) {
            (void)FM_Work_scheduleAfter(&medium_work, STAMP_QUIET_MS);
            return;
        }
    }
    if (!camera_quiet() || FM_Cardio_busy()) return;       /* their events come back here */
    /* Our own open file holds one of stock's tokens. */
    issued = !FM_Cardio_stockBusyBesides(&job) && start();
    if (!issued) (void)FM_Work_scheduleAfter(&medium_work, STOCK_RETRY_MS);
}
FM_ON_WORK(FM_CameraStateChanged, medium_work);

static bool stamps_missing(void)
{
    struct FM_CardioFolder *f;
    for (f = folders; f; f = f->next)
        if (f->stamp == FM_CARDIO_STAMP_UNKNOWN) return true;
    return false;
}

static void job_completed(const struct FM_CardJobCompleted *event)
{
    const struct FM_CardioJob *done = event->job;
    struct FM_CardioFolder *f;
    if (done == &job || PHASE(phase_word) == UNDECIDED) {
        (void)FM_Work_schedule(&medium_work);
        return;
    }
    /* A write of ours moves the stamps of its folder. An abandoned one (no
     * job) names no folder. One that the sleep cut off is judged by content
     * where the owner keeps it. */
    if (!done || FM_CardioQueue_changesMedium(done->op))
        for (f = folders; f; f = f->next)
            if (!done || (!strcmp(f->folder, done->folder) &&
                          (event->status != FM_CARDIO_INTERRUPTED || !f->content))) {
                f->writes++;
                f->stamp = FM_CARDIO_STAMP_UNKNOWN;
            }
    if (stamps_missing()) (void)FM_Work_scheduleAfter(&medium_work, STAMP_QUIET_MS);
}
FM_ON(FM_CardJobCompleted, job_completed);
