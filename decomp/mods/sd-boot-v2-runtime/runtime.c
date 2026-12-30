/* Confirm the selected SD release once stock reaches its normal UI.
 *
 * Stage 2 publishes the selected gen/slot and the chained flag in the shared
 * boot record. Once the camera has started (REC, playback or a menu: a MENU
 * press during startup must not keep the release unconfirmed) this worker
 * reads both system manifests
 * through the stock file system service, checks the boot patch's outcome
 * record, confirms the matching release in STATE.JSN, and, for an FM_EXR2.NEW
 * boot, also marks the stage-2 trial confirmed. A boot whose patch did not
 * apply every group is not a FujiMod boot: it records the error and restarts
 * the camera. The next stage-2 boot performs the replace-helper promotion on
 * FatFs, where rename is real.
 *
 * On EXR II, stage 3 opens a session in HEALTH.JSN at every boot. Once it
 * has confirmed the release at REC, the worker closes it, so the next boot
 * does not count this one as a crash (lib/sd-boot-v2-health). A boot that
 * confirms is healthy however soon it ends: a quick power-on, shot and
 * power-off counts nothing. */
/* The XPP release worker may run before stock enables VFP for this task.
 * Integer-only code can still emit NEON (e.g. the all-ones cycle sentinel).
 * Thumb VFP instructions cannot use stock's ARM-state lazy-enable trap. */
#if defined(XPP_TARGET) && defined(__arm__)
#pragma GCC target("general-regs-only")
#endif
#include "fm_event.h"
#include "fm_stack_budget.h"
#include <string.h>
#include "x70mod.h"
#include "api.h"
#include "x70_lifetime.h"
#include "x70_cardio_store.h"
#include "fm_cardio_events.h"
#include "fm_caches.h"
#include "x70_ota_store.h"
#include "x70_ota_running_store.h"
#ifndef XPP_TARGET
#include "fm_boot_health_file.h"
#include "x70_ota_cycles.h"
#include "fm_boot_timeline.h"
#endif
#include "x70_ota_runtime.h"
#include "attempts.h"
#include "fm_boot_message.h"
#include "fm_boot_patch_outcome.h"
#include "fm_camera_state.h"
#include "fm_tasks.h"
#include "sd_boot_v2_runtime_release.generated.h"

#ifdef XPP_TARGET
extern int dispatch_delay_request(int);
#define FM_STAGE2_RECORD_BASE SD_BOOT_V2_RUNTIME_RECORD_BASE
#define RESIDENT_BASE SD_BOOT_V2_RUNTIME_RESIDENT_BASE
#define CARD_ALIGNMENT 64u
#else
#include "x70_ota_cycles.h"
#include "dram_target.generated.h"
#include "fm_stage2_layout.h"
#include "fm_camera_restart.h"
#include "sd_boot_v2_patch_facts_target.generated.h"
#define RESIDENT_BASE SD_BOOT_V2_PATCH_FACTS_BOOT_PATCH_RESIDENT_BASE
#define CARD_ALIGNMENT 32u
#endif

/* Extension consumers link the loader; confirmation alone does not need it.
 * Keep this optional import and the pack path independent of its headers.
 * tests/test_pack_path.py checks the path against lib/extension. */
#define PACK_PATH "/lib/extensions.bin"
extern int FM_Extension_setPack(const char *path) __attribute__((weak));

/* The release identity this runtime confirms, the build target's (stage 2
 * publishes the same identity in the boot record). */
const char x70_ota_release_identity[] = SD_BOOT_V2_RUNTIME_RELEASE_IDENTITY;

/* cardio-store sends stack-backed state text to asynchronous storage. The
 * deepest step (confirm: parse and write STATE.JSN) peaks at about 4 KB in the
 * emulator, so 8 KB leaves twice that. */
X70_SHARED unsigned char FM_release_worker_stack[8192] __attribute__((aligned(8)));
#ifdef XPP_TARGET
static X70_SHARED FM_TaskId worker_task;
#else
static X70_SHARED FM_TaskId worker_task;
static X70_SHARED volatile unsigned int waiting_for_start, waiting_for_sd_card;
#endif

static void worker_sleep(unsigned int milliseconds)
{
    (void)FM_Tasks_park(worker_task, milliseconds);
}

/* Keep the worker's buffers on dedicated cache lines. EXR II passes the
 * storage task an uncached alias. XPP uses the same card data region as
 * the other native Cardio consumers. */
struct runtime_work {
    struct x70_cardio_store cardio;
    struct x70_ota_manifest manifest_a, manifest_b;
    struct x70_ota_state_workspace workspace;
    struct x70_ota_store store;
    struct x70_ota_last_boot boot;
} __attribute__((aligned(CARD_ALIGNMENT)));
static struct runtime_work *work;
#ifdef XPP_TARGET
/* The XPP image has no lifetime heap provider. Reserve complete cache lines
 * in the image's data region, where pending Cardio users retain ownership. */
#if defined(FM_XT20_BULK_REGION)
X70_DATA_REGION_BULK(ota_release_work) struct runtime_work FM_release_work;
#else
X70_DATA_REGION_ZERO(ota_release_work) struct runtime_work FM_release_work;
#endif
#else
#define WORK_BYTES ((sizeof(struct runtime_work) + CARD_ALIGNMENT - 1u) & ~(CARD_ALIGNMENT - 1u))
static void *work_block;
#endif

/* The worker's last step, read over USB when a camera boot never confirms. */
enum {
    FM_RUNTIME_STARTED = 1,     /* late init found a valid stage-2 record */
    FM_RUNTIME_STARTED_UI = 2,  /* REC, playback or a menu reached */
    FM_RUNTIME_NO_CARD = 3,     /* the SD card was not ready */
    FM_RUNTIME_READ_FAILED = 4, /* a manifest read failed; retried later */
    FM_RUNTIME_MANIFESTS = 5,   /* both manifests read */
    FM_RUNTIME_OTHER_BOOT = 6,  /* the record names no current release */
    FM_RUNTIME_UNPATCHED = 7,   /* restarting: the patch did not apply */
    FM_RUNTIME_CONFIRMED = 8,   /* x70_ota_confirm returned */
    FM_RUNTIME_WAIT_PATCH = 9,  /* a later XPP patch trigger is still pending */
    FM_RUNTIME_HEALTH_CLOSED = 10, /* HEALTH.JSN closed after confirming */
    FM_RUNTIME_SD_CARD_CHANGED = 11 /* a write was refused: starting over with the SD card now in */
};
X70_SHARED struct fm_sd_boot_runtime_status {
    unsigned int magic;         /* "RTS1" */
    unsigned int step;
    unsigned int attempts;
    int manifest_a, manifest_b; /* x70_ota_manifest_read results */
    int confirm;                /* x70_ota_confirm result */
    int health;                 /* FM_BootHealth_write result when closing */
} fm_sd_boot_runtime_status;

/* The release this boot confirmed, which the worker's session close names, and
 * the SD card it was confirmed on. */
static int confirmed_slot = -1, confirmed_gen;
static FM_CardioMedium confirmed_on;
static int running_gen = -1;

int FM_Release_runningGeneration(void)
{
    return running_gen;
}

static int no_hash_init(void *context)
{
    (void)context;
    return -1;
}

static int no_hash_update(void *context, const void *data, unsigned int length)
{
    (void)context;
    (void)data;
    (void)length;
    return -1;
}

static int no_hash_finish(void *context, unsigned char digest[32])
{
    (void)context;
    (void)digest;
    return -1;
}

static const struct x70_ota_sha256 sha256_ops = {
    0, no_hash_init, no_hash_update, no_hash_finish
};

#ifndef XPP_TARGET
void cpu_driver_initialize_subsystems(void);
int image_timer_initialize(void (*error_callback)(void));

/* Carry the last live PMCCNTR interval into the stock image-timer epoch. */
static int boot_image_timer_initialize(void (*error_callback)(void))
{
    struct fm_stage2_boot_record record;
    unsigned int control, enabled;
    memcpy(&record, (const void *)FM_STAGE2_RECORD_BASE, sizeof record);
    if (fm_stage2_record_valid(&record, x70_ota_release_identity)) {
        __asm__ volatile ("mrc p15, 0, %0, c9, c12, 0" : "=r" (control));
        __asm__ volatile ("mrc p15, 0, %0, c9, c12, 1" : "=r" (enabled));
        if ((control & 1u) && (enabled & 0x80000000u))
            (void)fm_boot_cycles_snapshot();
    }
    return image_timer_initialize(error_callback);
}
FM_HOOK_CALL(cpu_driver_initialize_subsystems, image_timer_initialize, 1,
              boot_image_timer_initialize);

/* A wake posted just before kernel_sleep_task is retained by the kernel.
 * The boot path also rechecks after publishing the automatically assigned id. */
static int camera_started(void)
{
    return FM_CameraState_normalMode(FM_CameraState_mode());
}

static void wake_at_start(void)
{
    if (waiting_for_start && worker_task && camera_started())
        (void)FM_Tasks_wake(worker_task);
}
static X70_SHARED void (*mode_wake)(void);
static void camera_mode_changed(void)
{
    void (*wake)(void) = *(void (* volatile *)(void))&mode_wake;
    if (wake) wake();
}
FM_ON(FM_CameraStateChanged, camera_mode_changed);

static void sd_card_changed(void)
{
    if (waiting_for_sd_card && worker_task) (void)FM_Tasks_wake(worker_task);
}
FM_ON(FM_CardChanged, sd_card_changed);
#endif

/* EXR II snapshots at boot because Wi-Fi can reclaim its resident range.
 * XPP keeps a separate fixed loader reservation and can read it later. */
static struct fm_boot_patch_outcome outcome_copy;

static int patch_outcome_valid(const struct fm_boot_patch_outcome *outcome)
{
    return outcome->magic == FM_BOOT_PATCH_OUTCOME_MAGIC
        && outcome->version == FM_BOOT_PATCH_OUTCOME_VERSION
        && outcome->size == FM_BOOT_PATCH_OUTCOME_SIZE
        && outcome->group_count <= FM_BOOT_PATCH_OUTCOME_GROUPS;
}

/* Heads a failure entry with the firmware, the release and its generation, as
 * stage 3 heads its own. */
static void log_head(struct fm_boot_message *line,
                     const struct fm_stage2_boot_record *record)
{
    fm_boot_message_begin(line, x70_ota_release_identity);
    fm_boot_message_text(line, " release ");
    fm_boot_message_text(line, record->slot ? "B" : "A");
    fm_boot_message_text(line, " gen ");
    fm_boot_message_u32(line, record->gen);
    fm_boot_message_text(line, ": ");
}

/* The release reached REC unpatched, so record the error before restarting. */
static void record_unpatched(struct runtime_work *w,
                              const struct fm_stage2_boot_record *record,
                              const struct fm_boot_patch_outcome *outcome)
{
    struct x70_ota_state state;
    struct fm_boot_message line;

    log_head(&line, record);
    if (outcome->magic != FM_BOOT_PATCH_OUTCOME_MAGIC) {
        fm_boot_message_text(&line, "no boot patch outcome record");
    } else {
        fm_boot_message_text(&line, "patch incomplete: ");
        fm_boot_message_u32(&line, outcome->state);
        fm_boot_message_text(&line, " of ");
        fm_boot_message_u32(&line, outcome->group_count);
        fm_boot_message_text(&line, " groups applied");
    }
    fm_boot_message_text(&line, "\nrelease ");
    fm_boot_message_text(&line, record->slot ? "B" : "A");
#ifdef XPP_TARGET
    fm_boot_message_text(&line, " not confirmed");
#else
    fm_boot_message_text(&line, " not marked failed; restarting");
#endif
    if (x70_ota_state_read(&w->store, &state, &w->workspace) >= 0 &&
        state.last_boot.present && state.last_boot.slot == (int)record->slot &&
        state.last_boot.gen == (int)record->gen) {
        state.last_boot.result = X70_OTA_BOOT_PATCH_INCOMPLETE;
#ifndef XPP_TARGET
        state.last_boot.rec_cycles = *(volatile unsigned long long *)FM_BOOT_CYCLES_BASE;
        state.last_boot.time_fields |= X70_OTA_TIME_REC;
#endif
        memcpy(state.last_boot.error, line.text, sizeof state.last_boot.error);
        (void)x70_ota_state_write(&w->store, &state);
    }
}

static bool changed_sd_card(FM_CardioMedium medium)
{
    return FM_CardioCheckMedium(medium) == FM_CARDIO_STALE_MEDIUM;
}

/* 1 leaves nothing more to do; 0 requests a retry. */
static int run_once(struct runtime_work *w, int final_attempt)
{
    struct x70_ota_store *store = &w->store;
    struct x70_ota_state_workspace *workspace = &w->workspace;
    struct x70_ota_manifest *manifest_a = &w->manifest_a, *manifest_b = &w->manifest_b;
    struct fm_stage2_boot_record record;
    struct x70_ota_runtime_plan plan;
    int slot_gen[2];
    int result;

    memcpy(&record, (const void *)FM_STAGE2_RECORD_BASE, sizeof record);
    if (!fm_stage2_record_valid(&record, x70_ota_release_identity)) return 1;
    fm_sd_boot_runtime_status.attempts++;
    /* Everything below reads and writes this SD card, or fails. */
    if (!x70_cardio_store_bind(&w->cardio)) {
        fm_sd_boot_runtime_status.step = FM_RUNTIME_NO_CARD;
        return 0;
    }

    result = x70_ota_manifest_read(store, 0, manifest_a);
    fm_sd_boot_runtime_status.manifest_a = result;
    if (result < 0) manifest_a->parsed = 0;
    result = x70_ota_manifest_read(store, 1, manifest_b);
    fm_sd_boot_runtime_status.manifest_b = result;
    if (result < 0) manifest_b->parsed = 0;
    /* A missing manifest is an answer; a failed read is not. */
    if (fm_sd_boot_runtime_status.manifest_a == X70_OTA_ERROR_IO ||
        fm_sd_boot_runtime_status.manifest_b == X70_OTA_ERROR_IO) {
        fm_sd_boot_runtime_status.step = FM_RUNTIME_READ_FAILED;
        return 0;
    }
    fm_sd_boot_runtime_status.step = FM_RUNTIME_MANIFESTS;
    slot_gen[0] = manifest_a->parsed ? manifest_a->gen : -1;
    slot_gen[1] = manifest_b->parsed ? manifest_b->gen : -1;
    if (!x70_ota_runtime_decide(&record, x70_ota_release_identity, slot_gen, &plan)) {
        fm_sd_boot_runtime_status.step = FM_RUNTIME_OTHER_BOOT;
        return 1;
    }
    running_gen = plan.gen;
#ifdef XPP_TARGET
    /* The first camera mode event can precede the segment 7 patch trigger. */
    memcpy(&outcome_copy, (const void *)(RESIDENT_BASE + FM_BOOT_PATCH_OUTCOME_OFFSET),
           sizeof outcome_copy);
    if (!final_attempt && patch_outcome_valid(&outcome_copy) &&
        outcome_copy.state < outcome_copy.group_count) {
        fm_sd_boot_runtime_status.step = FM_RUNTIME_WAIT_PATCH;
        return 0;
    }
#else
    (void)final_attempt;
#endif
    if (!patch_outcome_valid(&outcome_copy) || outcome_copy.state != outcome_copy.group_count) {
        fm_sd_boot_runtime_status.step = FM_RUNTIME_UNPATCHED;
        record_unpatched(w, &record, &outcome_copy);
#ifdef XPP_TARGET
        return 1;
#else
        fm_camera_restart();
#endif
    }
    {
        const struct x70_ota_manifest *manifest =
            plan.slot ? manifest_b : manifest_a;
        char hash[X70_OTA_HASH_SIZE];
        char path[X70_OTA_PATH_SIZE];

        /* A release without a pack leaves every load NO_PACK. */
        if (FM_Extension_setPack &&
            x70_ota_manifest_hash(manifest, PACK_PATH, hash) == 1 &&
            x70_ota_store_path(store, hash, path + 1,
                               sizeof path - 1) == 0) {
            /* The store names card-root-relative paths; setPack takes the
             * absolute form. */
            path[0] = '/';
            (void)FM_Extension_setPack(path);
        }
    }
    memset(&w->boot, 0, sizeof w->boot);
#ifdef XPP_TARGET
    unsigned long long cycles = X70_OTA_CYCLES_UNMEASURED;
#else
    unsigned long long cycles = *(volatile unsigned long long *)FM_BOOT_CYCLES_BASE;
    w->boot.stage1 = (enum x70_ota_stage1_source)
        fm_boot_timeline_word(FM_BOOT_WORD_STAGE1_SOURCE);
    w->boot.stage2_cycles = fm_boot_timeline_word(FM_BOOT_STEP_STAGE2);
    w->boot.stage3_cycles = fm_boot_timeline_word(FM_BOOT_STEP_STAGE3);
    w->boot.patch_cycles = fm_boot_timeline_word(FM_BOOT_STEP_STAGE3_BOOT_FILES);
    w->boot.time_fields = X70_OTA_TIME_STAGE2 | X70_OTA_TIME_STAGE3 | X70_OTA_TIME_PATCH;
#endif
    result = x70_ota_confirm(store, plan.slot, plan.gen, plan.chained, cycles, &w->boot, workspace);
    fm_sd_boot_runtime_status.confirm = result;
    fm_sd_boot_runtime_status.step = changed_sd_card(w->cardio.medium) ? FM_RUNTIME_SD_CARD_CHANGED
                                                                       : FM_RUNTIME_CONFIRMED;
    if (result >= 0) {
        confirmed_slot = plan.slot;
        confirmed_gen = plan.gen;
        confirmed_on = w->cardio.medium;
    }
    return result == X70_OTA_ERROR_IO ? 0 : 1;
}

/* XPP uses static storage. EXR II isolates whole cache lines from the heap
 * headers, flushes them once and uses the uncached alias thereafter. */
static struct runtime_work *work_take(void)
{
#ifdef XPP_TARGET
    return &FM_release_work;
#else
    unsigned char *block = x70_malloc(WORK_BYTES + 2u * CARD_ALIGNMENT);
    unsigned char *lines;
    if (!block) return 0;
    lines = (unsigned char *)(((unsigned int)block + CARD_ALIGNMENT - 1u) & ~(CARD_ALIGNMENT - 1u));
    FM_Caches_transfer(lines, WORK_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    work_block = block;
    return (struct runtime_work *)((unsigned int)lines | DRAM_UNCACHED_ALIAS);
#endif
}

/* Free the block unless the card queue may still be writing into it (the
 * block is then kept, and the lifetime teardown frees it). */
static void work_release(void)
{
    unsigned int tries;
    if (!work) return;
    for (tries = 0; tries < 15u && !x70_lifetime_stopping() &&
         (FM_cardioActive == &work->cardio.job || FM_cardioHold); ++tries)
        worker_sleep(1000);
#ifndef XPP_TARGET
    if (!x70_lifetime_stopping() && FM_cardioActive != &work->cardio.job &&
        !FM_cardioHold)
        x70_free(work_block);
    work_block = 0;
#endif
    work = 0;
}

#ifndef XPP_TARGET
/* Closing the session needs only the card store, so it holds none of the
 * confirmation's working memory. The close is one write over
 * HEALTH.JSN in place, which stage 3 keeps at one size: no temporary file
 * and no delete (a stock delete rebuilds the DCIM catalog). It goes to the SD
 * card the release was confirmed on; on another one, confirming starts over. */
struct health_work {
    struct x70_cardio_store cardio;
    struct x70_ota_store store;
    char path[X70_OTA_PATH_SIZE];
    char text[FM_BOOT_HEALTH_TEXT_SIZE];
} __attribute__((aligned(CARD_ALIGNMENT)));
#define HEALTH_WORK_BYTES ((sizeof(struct health_work) + CARD_ALIGNMENT - 1u) & ~(CARD_ALIGNMENT - 1u))

static bool close_session(void)
{
    struct FM_BootHealth closed;
    struct health_work *health;
    unsigned char *block, *lines;
    unsigned int waited;
    int length, result;

    if (confirmed_slot < 0 || x70_lifetime_stopping()) return true;
    block = x70_malloc(HEALTH_WORK_BYTES + 2u * CARD_ALIGNMENT);
    if (!block) return false;
    lines = (unsigned char *)(((unsigned int)block + CARD_ALIGNMENT - 1u) & ~(CARD_ALIGNMENT - 1u));
    FM_Caches_transfer(lines, HEALTH_WORK_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    health = (struct health_work *)((unsigned int)lines | DRAM_UNCACHED_ALIAS);
    x70_cardio_store_init(&health->cardio, worker_task);
    x70_ota_running_store_init(&health->store, x70_cardio_store_ops(&health->cardio),
                               &sha256_ops, "", x70_ota_release_identity);
    FM_BootHealth_closed(confirmed_slot, confirmed_gen, &closed);
    length = FM_BootHealth_format(&closed, health->text, sizeof health->text);
    result = length < 0 ? length
           : FM_BootHealth_path(&health->store, health->path, sizeof health->path);
    if (!result)
        result = x70_cardio_store_bind(&health->cardio) != confirmed_on ? X70_OTA_ERROR_IO
            : x70_cardio_store_overwrite(&health->cardio, health->path, health->text,
                                         (unsigned int)length);
    fm_sd_boot_runtime_status.health = result;
    fm_sd_boot_runtime_status.step = changed_sd_card(confirmed_on) ? FM_RUNTIME_SD_CARD_CHANGED
                                                                   : FM_RUNTIME_HEALTH_CLOSED;
    /* As work_release: free only once the card queue is done with it. */
    for (waited = 0; waited < 15u && !x70_lifetime_stopping() &&
         (FM_cardioActive == &health->cardio.job || FM_cardioHold); ++waited)
        worker_sleep(1000);
    if (!x70_lifetime_stopping() && FM_cardioActive != &health->cardio.job &&
        !FM_cardioHold)
        x70_free(block);
    return result != X70_OTA_ERROR_IO;
}
#endif

/* ---- The steps of attempts.c ------------------------------------------- */
bool FM_ReleaseAttempt_waitForSdCard(void)
{
#ifndef XPP_TARGET
    /* A sleep or an SD card door left open may last for hours: no timer and
     * no working memory meanwhile. A body that reports no SD card changes
     * finds the SD card missing in the attempt itself. */
    if (FM_Cardio_supports(FM_CARDIO_REPORTS_CHANGES) && !FM_Cardio_ready()) {
        fm_sd_boot_runtime_status.step = FM_RUNTIME_NO_CARD;
        work_release();
        waiting_for_sd_card = 1;
        __sync_synchronize();
        while (!x70_lifetime_stopping() && !FM_Cardio_ready())
            (void)FM_Tasks_park(worker_task, 0);
        waiting_for_sd_card = 0;
    }
#endif
    return !x70_lifetime_stopping();
}

bool FM_ReleaseAttempt_confirm(bool last)
{
    confirmed_slot = -1;
    if (!work) {
        work = work_take();
        if (!work) return false;
        x70_cardio_store_init(&work->cardio, worker_task);
        /* A confirmed release's later boots write nothing here: on EXR II
         * a STATE.JSN replace is two stock deletes, each of which rebuilds
         * the DCIM catalog (about 2.7 s each on the X-E2S). */
        x70_ota_running_store_init(&work->store, x70_cardio_store_ops(&work->cardio),
                                   &sha256_ops, "", x70_ota_release_identity);
    }
    return run_once(work, last);
}

bool FM_ReleaseAttempt_close(void)
{
#ifdef XPP_TARGET
    return true;
#else
    work_release();
    return close_session();
#endif
}

void FM_ReleaseAttempt_pause(unsigned int milliseconds)
{
    worker_sleep(milliseconds);
}

FM_STACK_TASK(worker, 8192);
static void worker(void *unused)
{
    (void)unused;

#ifndef XPP_TARGET
    waiting_for_start = 1;
    __sync_synchronize();
    while (!x70_lifetime_stopping() && !camera_started())
        (void)FM_Tasks_park(worker_task, 0);
    waiting_for_start = 0;
    if (x70_lifetime_stopping()) {
        for (;;) (void)FM_Tasks_park(worker_task, 0);
    }
#endif
    fm_sd_boot_runtime_status.step = FM_RUNTIME_STARTED_UI;

    FM_ReleaseAttempts_run();
    /* Done: the working memory goes back to the heap, and the worker stays
     * parked without a timer. */
    work_release();
    for (;;)
        if (!FM_Tasks_park(worker_task, 0)) break;
}

static void boot(void)
{
    struct fm_stage2_boot_record record;
    const struct FM_TaskConfig config = {
        .channel = 0, .priority = 12, .stack_bytes = sizeof FM_release_worker_stack,
        .entry = worker, .context = 0, .stack = FM_release_worker_stack,
        .name = "FM_RELEASE", .cores = 1
    };
    if (worker_task || !FM_CameraState_normalMode(FM_CameraState_mode()))
        return;
    memcpy(&record, (const void *)FM_STAGE2_RECORD_BASE, sizeof record);
    if (!fm_stage2_record_valid(&record, x70_ota_release_identity)) return;
    fm_sd_boot_runtime_status.magic = 0x31535452u;
    fm_sd_boot_runtime_status.step = FM_RUNTIME_STARTED;
#ifndef XPP_TARGET
    memcpy(&outcome_copy, (const void *)(RESIDENT_BASE + FM_BOOT_PATCH_OUTCOME_OFFSET),
           sizeof outcome_copy);
    mode_wake = wake_at_start;
#endif
    if (!FM_Tasks_start(&config, &worker_task)) return;
#ifndef XPP_TARGET
    wake_at_start();
#endif
}

#ifdef XPP_TARGET
FM_ON(FM_CameraStateChanged, boot);
#else
FM_ON(FM_BootBackground, boot);
#endif
