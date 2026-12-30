/* One producer on the recording task, one consumer on the network worker.
 * The capture callback only publishes paths. The worker owns the file
 * cursor and both buffers. At most one asynchronous read overlaps a send. */
#include "fm_camera_state.h"
#include "fm_wifi_location.h"
#include "fm_wifi_heap.h"
#include "fm_rec_buffers.h"
#include "speed.h"
#include "flight.h"
#include "fm_cardio_events.h"
#include "fm_lifetime_drain.h"
#include "fm_memory.h"
#include "fm_memory_plan.h"
#include "fm_critical_sections.h"
#include "fm_net_worker.h"
#include "fm_picture_naming.h"
#include "fm_poll.h"
#include "fm_rec_photo.h"
#include "fm_work.h"
#include "x70_timer_clock.h"
#include "x70_menu.h"
#include "x70_wifi_control.h"
#include "link.h"
#include "erase.h"
#include "socket.h"
#include "fm_power_hold.h"
#include "indicator.h"
#include "x70_save_data.h"
#include "x70_settings.h"
#include "pair.h"
#include "settings.h"
#include "fm_menu_events.h"
#include "fm_rec_pairing.h"
#include "fm_stack_budget.h"
#include <string.h>

#if FM_REC_BATTERY
#include "fm_battery_sample.h"

/* Test images only. Reserve start, at most 360 scheduled observations and
 * a terminal sample. Publish immutable rows before incrementing count. */
struct FM_RecBatteryRow {
    unsigned elapsed_ms, worker_wakes, waits;
    unsigned short adc;
    unsigned char level, link;
};
_Static_assert(sizeof(struct FM_RecBatteryRow) == 16, "USB battery sample ABI");
enum { BATTERY_CAPACITY = 362 };
X70_SHARED volatile struct {
    unsigned run, sample_seconds, count;
    struct FM_RecBatteryRow rows[BATTERY_CAPACITY];
} FM_RecBattery;
#endif

#define QUEUE 64u
/* A run's planned transfer block: the single-buffer read when capture owns
 * the JPEG slots (FM_RecBuffers lends them otherwise), and the erase scratch. */
#define TRANSFER_READ FM_REC_ERASE_SCRATCH_BYTES
#define TRANSFER_BLOCK (TRANSFER_READ + 64)
_Static_assert(TRANSFER_READ <= FM_REC_CHUNK, "transfer read size");

enum phase {
    IDLE, PAIRING, STARTING, JOINING, LIST, LISTED, READ, SENDING, MEASURING, DRAINING, STOPPING, LISTENING, PROBING, CLEANUP
};
struct Ticket {
    struct FM_RecPhoto photo;
    unsigned bytes;
    unsigned char token[16];
};
struct Delivery {
    struct FM_RecPhoto queue[QUEUE];
    volatile unsigned int produced, consumed;
    volatile unsigned int saved, dropped;
    struct FM_RecDiagnostics diagnostics;
    unsigned int offset;
    struct FM_CardioJob job;
    struct FM_CardioEntry file;
    struct FM_MemoryBlock buffer;
    unsigned char pairing[36];
    enum phase state;
    unsigned int failures, read_failures, gateway;
    int station, wifi_event, quiet;
    unsigned int paused;
    volatile enum FM_RecIndicatorPhase warning;
    volatile int armed;
    FM_Poll wlan;
    struct FM_RecPairing hotspot;
    volatile int replacing;
    struct FM_RecBuffers pool;
    unsigned read_bytes, front, read_start, started;
    unsigned run_bytes, run_epoch;
    volatile unsigned cancel_run;
    enum FM_RecFailure ending;
    volatile unsigned reading;
    volatile int admission; /* 0 open, 1 submitting, 2 draining */
    volatile unsigned int cancel_to, cancel_pending;
    struct FM_RecPriorityScope priorities;
    struct FM_RecPriorities benchmark_priorities;
    const char *volatile check_status;
    int checking, standby, trial, held;
    unsigned next_probe;
    int restore_test_hold;
    /* Only the worker writes tickets. The producer can immediately reuse
     * retired queue slots, so never resolve a request through the queue. */
    struct Ticket tickets[QUEUE];
    unsigned issued, cleanup_start, commands;
    int reviewing;
#if FM_REC_BATTERY
    unsigned next_sample, worker_wakes;
#endif
};

X70_SHARED static struct Delivery *flow;
static int testing(void) { return flow->run_bytes || flow->trial; }
static void poll_station(void) { FM_Poll_run(&flow->wlan); }
FM_WORK_DEFINE(station_work, poll_station, FM_PHASE_OVERLAYS);
static void launch(void);
static int advance(void *context);
FM_WORK_DEFINE(deliver, launch, FM_PHASE_OVERLAYS);


static int schedule(unsigned int ms)
{
    /* A refused timer does not transfer ownership to a pairing request. */
    return FM_Work_scheduleAfter(&deliver, ms) >= 0;
}

/* The QR scanner has the memory Wi-Fi needs (lib/wifi). Sync starts by
 * itself only after the photographer leaves it. */
static void kick(void)
{
    if (FM_recAutoSend && !flow->replacing && !FM_WifiHeap_wanted() && flow->produced != flow->consumed && __sync_bool_compare_and_swap(&flow->armed, 0, 1))
        schedule(500);
}

/* Take the same exclusive admission as pairing. A configuration change
 * cannot split a file or resize memory that a DMA request still owns. */
static void release_idle(void)
{
    __sync_lock_release(&flow->armed);
    __sync_synchronize();
    if (flow->replacing) FM_RecPair_ready();
    else kick();
}

static int claim_idle(void)
{
    if (!__sync_bool_compare_and_swap(&flow->armed, 0, 3)) return 0;
    if (flow->replacing || flow->produced != flow->consumed) {
        release_idle();
        return 0;
    }
    return 1;
}

/* An idle Sync connection never offers a file or changes a receipt. A shot
 * arriving while joining takes priority and reuses the same station. */
static void open_standby(void);
FM_WORK_DEFINE(standby_work, open_standby, FM_PHASE_OVERLAYS);

static void connect_after(unsigned ms)
{
    if (!x70_lifetime_stopping()) (void)FM_Work_scheduleAfter(&standby_work, ms);
}

void FM_RecDelivery_phoneLoaded(void)
{
    connect_after(3000);
}

static void open_standby(void)
{
    if (!flow || x70_lifetime_stopping() || !FM_RecDelivery_phoneName(NULL, 0)) return;
    if (!x70_settings_loaded(&save_data_settings)) { connect_after(3000); return; }
    if (!FM_recAutoSend || !FM_WifiLocation_enabled() || FM_WifiHeap_wanted()) return;
    if (!FM_CameraState_recIdle() || !claim_idle()) { connect_after(5000); return; }
    flow->standby = 1;
    flow->run_epoch = FM_Cardio_mediaEpochSeen();
    __sync_synchronize();
    flow->armed = 1;
    if (!schedule(0)) {
        flow->standby = 0;
        release_idle();
    }
}

static void scanner_left(void)
{
    if (!flow) return;
    kick();
    FM_RecDelivery_phoneLoaded();
}
FM_ON(FM_WifiHeapLeft, scanner_left);

static int start_run(unsigned sequence, unsigned bytes, struct FM_RecPriorities priorities)
{
    flow->benchmark_priorities = priorities;
    for (unsigned i = 0; i < FM_REC_TASKS; ++i) FM_RecSpeed_result.priority[i] = 0;
    flow->run_bytes = bytes;
    flow->cancel_run = 0;
    flow->run_epoch = FM_Cardio_mediaEpochSeen();
    FM_RecSpeed_result.run = sequence;
    FM_RecSpeed_result.error = FM_RecSpeed_result.bytes = FM_RecSpeed_result.elapsed_ms = 0;
    FM_RecSpeed_result.phase = FM_RUN_PENDING;
    __sync_synchronize();
    flow->armed = 1;
    if (schedule(0)) return 1;
    flow->run_bytes = flow->trial = 0;
    FM_RecSpeed_result.phase = FM_RUN_FAILED;
    if (flow->checking) flow->check_status = "BUSY";
    flow->checking = 0;
    release_idle();
    return 0;
}

int FM_RecDelivery_idleTest(const struct FM_RecIdle *trial, unsigned sample_seconds)
{
    if (!flow || x70_lifetime_stopping() || !claim_idle()) return 0;
    flow->trial = 1;
#if FM_REC_BATTERY
    FM_RecBattery.run = 0;
    __sync_synchronize();
    FM_RecBattery.count = 0;
    FM_RecBattery.sample_seconds = sample_seconds;
    __sync_synchronize();
    FM_RecBattery.run = trial->run;
#else
    (void)sample_seconds;
#endif
    FM_RecIdle_result = *trial;
    return start_run(trial->run, 0, FM_RecSpeed_config.priorities);
}

int FM_RecDelivery_configure(const struct FM_RecSpeed *speed, unsigned sequence, unsigned bytes)
{
    if (!flow || x70_lifetime_stopping()) return 0;
    if (bytes == ~0u) {
        if (!testing()) return 0;
        flow->cancel_run = 1;
        if (flow->state == PROBING) schedule(0);
        return 1;
    }
    if (!claim_idle()) return 0;
    struct FM_RecSpeed settings = *speed;
    if (bytes) settings.priorities = FM_RecSpeed_config.priorities;
    FM_RecSpeed_config = settings;
    if (bytes) return start_run(sequence, bytes, speed->priorities);
    release_idle();
    return 1;
}

int FM_RecDelivery_canConnect(void)
{
    return flow && !flow->armed && !flow->replacing && flow->produced == flow->consumed &&
           !x70_lifetime_stopping();
}

void FM_RecDelivery_connect(void)
{
    if (!FM_RecDelivery_canConnect() || !claim_idle()) return;
    /* A single known byte on the RAM channel authenticates both ends.
     * No file offer, transfer preference change or automatic retry. */
    flow->checking = 1;
    flow->check_status = "CONNECTING";
    (void)start_run(0, 1, FM_RecSpeed_config.priorities);
    FM_MenuChanged_emit();
}

unsigned int FM_RecDelivery_queueCount(void)
{
    if (!flow) return 0;
    unsigned int depth = flow->produced - flow->consumed;
    return depth <= QUEUE ? depth : 0;
}

const char *FM_RecDelivery_transferStatus(void)
{
    const char *status = flow ? flow->check_status : NULL;
    if (status && !FM_RecDelivery_queueCount() &&
        flow->run_epoch == FM_Cardio_mediaEpochSeen()) return status;
    if (!FM_recAutoSend) return "OFF";
    if (!FM_RecDelivery_queueCount()) return "IDLE";
    if (flow->cancel_pending) return "CANCELING";
    if (flow->warning == FM_REC_PAIR_AGAIN) return "PAIR AGAIN";
    if (flow->warning == FM_REC_NO_WIFI) return "NO WI-FI";
    if (flow->paused) return "PAUSED";
    if (flow->state == IDLE && flow->failures) return "RETRYING";
    if (flow->state == READ || flow->state == SENDING) return "SENDING";
    return "CONNECTING";
}

/* Take a snapshot. Only the worker retires references, after outstanding
 * I/O returns. A subsequent capture must survive the cancellation. */
void FM_RecDelivery_cancelQueue(void)
{
    if (!flow || flow->produced == flow->consumed) return;
    flow->cancel_to = flow->produced;
    __sync_lock_test_and_set(&flow->cancel_pending, 1);
    if (flow->armed == 1 && flow->state == IDLE) schedule(0);
}

static int canceled(void)
{
    if (!__sync_bool_compare_and_swap(&flow->cancel_pending, 1, 0)) return 0;
    unsigned int head = flow->cancel_to;
    unsigned int count = head - flow->consumed;
    if (!count || count > QUEUE) return 0;
    flow->dropped += count;
    flow->consumed = head;
    flow->failures = flow->read_failures = 0;
    flow->warning = FM_REC_IDLE;
    FM_RecIndicator_update(FM_REC_IDLE, 0, 0, 0);
    return 1;
}

void FM_RecDelivery_settingChanged(void)
{
    if (!flow) return;
    if (FM_recAutoSend) { kick(); FM_RecDelivery_phoneLoaded(); }
    else if (flow->armed == 1 && flow->state == IDLE) schedule(0);
}

int FM_RecDelivery_claimPairing(void)
{
    if (!flow || x70_lifetime_stopping()) return -1;
    /* An approval stops retries even if the old phone never comes back.
     * Let any outstanding station operation or SD card range drain. */
    __sync_lock_test_and_set(&flow->replacing, 1);
    if (__sync_bool_compare_and_swap(&flow->armed, 0, 2)) {
        FM_Work_cancel(&deliver);
        return 1;
    }
    if (flow->state == IDLE || flow->state == PROBING) schedule(0);
    return 0;
}

void FM_RecDelivery_releasePairing(void)
{
    /* A previous receiver's backlog must never cross a trust change.
     * The original files stay on the SD card even on a failed write. */
    unsigned int head = flow->produced;
    flow->dropped += head - flow->consumed;
    flow->consumed = head;
    flow->failures = flow->read_failures = 0;
    flow->warning = FM_REC_IDLE;
    FM_RecIndicator_update(FM_REC_IDLE, 0, 0, 0);
    flow->check_status = NULL;
    __sync_lock_release(&flow->replacing);
    __sync_lock_release(&flow->armed);
    kick();
}

static void named(const struct FM_PictureNamed *event)
{
    unsigned int head;
    if (!flow || !FM_recAutoSend || memcmp(event->extension, ".JPG", 4)) return;
    head = flow->produced;
    if (head - flow->consumed >= QUEUE ||
        !FM_RecPhoto_parse(&flow->queue[head % QUEUE], event->path, FM_Cardio_mediaEpoch())) {
        ++flow->dropped;
        return;
    }
    __sync_synchronize();
    flow->check_status = NULL;
    flow->produced = head + 1;
    if (flow->state == PROBING) schedule(0);
    else kick();
}
FM_ON(FM_PictureNamed, named);

static void started(const struct FM_CardJobStarted *event)
{
    if (flow && event->job == &flow->job && flow->state == SENDING)
        flow->reading = event->job->generation;
}
FM_ON(FM_CardJobStarted, started);

static void completed(const struct FM_CardJobCompleted *event)
{
    if (!flow || event->job != &flow->job || event->generation != flow->job.generation) return;
    if (flow->reading && flow->reading == event->generation) {
        unsigned ms = FM_TimerClock_milliseconds() - flow->read_start;
        if ((int)ms < 0) ms = 0;
        FM_RecSpeed_result.read_ms += ms;
        if (ms > FM_RecMaxRead) FM_RecMaxRead = ms;
        __sync_lock_release(&flow->reading);
    }
    schedule(0);
}
FM_ON(FM_CardJobCompleted, completed);

static void launch(void)
{
    if (!flow || !__sync_bool_compare_and_swap(&flow->admission, 0, 1)) return;
    if (!x70_lifetime_stopping() && flow->armed == 1) {
        int passive = flow->state == LISTENING || flow->state == PROBING;
        if (fm_net_worker_busy() || fm_net_worker_start() ||
            (passive ? FM_NetWorker_submitPassive(advance, 0) : fm_net_worker_submit(advance, 0)))
            schedule(50);
    }
    __sync_lock_release(&flow->admission);
}

static void reset(void)
{
    flow->issued = 0;
    memset(flow->pairing, 0, sizeof flow->pairing);
    memset(&flow->hotspot, 0, sizeof flow->hotspot);
    if (flow->buffer.address && !FM_Cardio_transferPending()) {
        FM_Memory_release(flow->buffer);
        flow->buffer.address = 0;
    }
    if (!FM_recAutoSend) {
        flow->consumed = flow->produced;
        flow->warning = FM_REC_IDLE;
        FM_RecIndicator_update(FM_REC_IDLE, 0, 0, 0);
    }
    (void)canceled();
    flow->paused = 0;
    flow->station = flow->quiet = 0;
    flow->state = IDLE;
    if (FM_recAutoSend && !flow->replacing && !FM_WifiHeap_wanted() &&
        flow->produced != flow->consumed && flow->failures) {
        FM_MenuChanged_emit();
        ++flow->diagnostics.retries;
        schedule(1000u << (flow->failures < 6 ? flow->failures : 6));
        return;
    }
    release_idle();
    FM_MenuChanged_emit();
}

static void wifi_done(void *context, const struct x70_wifi_result *result)
{
    (void)context;
    flow->wifi_event = result->status ? X70_WIFI_EVENT_FAILED : result->event;
    if (flow->wifi_event == X70_WIFI_EVENT_JOINED) {
        ++flow->diagnostics.wifi_joins;
        flow->gateway = result->lease.router;
    }
}

static int wifi_ready(void)
{
    (void)x70_wifi_poll(FM_TimerClock_milliseconds());
    return flow->wifi_event != 0;
}

static void resumed(enum FM_PollResult result)
{
    if (result != FM_POLL_CANCELED) schedule(1);
}

static void await_wifi(enum phase next)
{
    flow->state = next;
    flow->wifi_event = 0;
    if (FM_Poll_start(&flow->wlan, wifi_ready, 50, 30000, resumed)) schedule(100);
}

/* A send can fail with the next DMA still writing. Never reuse its job
 * for Wi-Fi teardown or return a JPEG slot before that request drains. */
static int release_file(void)
{
    if (flow->reading || flow->job.state == FM_CARDIO_BUSY || FM_Cardio_transferPending()) return 0;
    if (FM_Cardio_streamOpen(&flow->job)) {
        (void)FM_Cardio_streamClose(&flow->job);
        return 0;
    }
    return FM_RecBuffers_release(&flow->pool);
}

static const char *check_result(enum FM_RecFailure failure)
{
    if (flow->cancel_run) return "CANCELED";
    switch (failure) {
    case FM_REC_OK: return "PHONE REACHED";
    case FM_REC_WIFI_START: return "WI-FI ERROR";
    case FM_REC_WIFI_JOIN: return "NO WI-FI";
    case FM_REC_INVALID_TAG:
    case FM_REC_PAIRING: return "PAIR AGAIN";
    case FM_REC_TCP:
    case FM_REC_PHONE_NONCE: return "NO RESPONSE";
    default: return "CHECK FAILED";
    }
}

#if FM_REC_BATTERY
static void battery_sample(unsigned age)
{
    unsigned n = FM_RecBattery.count;
    if (!FM_RecBattery.sample_seconds || n >= BATTERY_CAPACITY) return;
    if (n && age <= FM_RecBattery.rows[n - 1].elapsed_ms) return;
    struct FM_BatterySample b = FM_Battery_sample();
    FM_RecBattery.rows[n] = (struct FM_RecBatteryRow){
        age, flow->worker_wakes, FM_RecIdle_result.waits, b.adc, b.level, x70_wifi_link_state()
    };
    __sync_synchronize();
    FM_RecBattery.count = n + 1;
}
#endif

static int release_trial_power(void)
{
    if (flow->held) { flow->held = 0; FM_PowerHold_give(); }
    if (!flow->restore_test_hold) return 0;
    flow->restore_test_hold = 0;
    return FM_PowerHold_enableTest();
}

static void finish(enum FM_RecFailure failure)
{
#if FM_REC_BATTERY
    if (flow->state == PROBING) {
        unsigned age = FM_TimerClock_milliseconds() - flow->started;
        if ((int)age >= 0) battery_sample(age);
    }
#endif
    FM_RecLink_close();
    if (release_trial_power()) failure = FM_REC_POWER;
    if (!FM_RecPriority_end(&flow->priorities)) failure = FM_REC_PRIORITY;
    FM_RecFlight_end(failure, !failure && (!testing() || flow->cancel_run));
    flow->ending = failure;
    flow->state = DRAINING;
    if (!release_file()) { schedule(50); return; }
    flow->reading = 0;
    if (flow->standby) {
        flow->standby = 0;
        if (failure && FM_recAutoSend && !flow->replacing) connect_after(60000);
        failure = FM_REC_OK;
    }
    int measuring = testing();
    if (measuring) {
        if (flow->checking) {
            flow->check_status = flow->produced == flow->consumed ? check_result(failure) : NULL;
            flow->checking = 0;
            FM_MenuChanged_emit();
        }
        flow->run_bytes = flow->trial = 0;
        FM_RecSpeed_result.error = failure;
        __sync_synchronize();
        FM_RecSpeed_result.phase = flow->cancel_run ? FM_RUN_CANCELED :
                                   failure ? FM_RUN_FAILED : FM_RUN_DONE;
        failure = FM_REC_OK;
    }
    /* Teardown and transient transport errors say nothing about the
     * phone's credentials. Keep the warning until an authenticated offer
     * succeeds or the affected queue goes away. */
    if (failure == FM_REC_INVALID_TAG ||
        (failure == FM_REC_WIFI_JOIN && flow->warning != FM_REC_PAIR_AGAIN)) {
        flow->warning = failure == FM_REC_INVALID_TAG ? FM_REC_PAIR_AGAIN : FM_REC_NO_WIFI;
        FM_MenuChanged_emit();
    }
    if (flow->produced == flow->consumed) flow->warning = FM_REC_IDLE;
    FM_RecIndicator_update(flow->warning ? flow->warning : failure ? FM_REC_RETRY : FM_REC_IDLE,
                           flow->produced - flow->consumed, 0, 0);
    if (failure) {
        flow->diagnostics.last_failure = failure;
        ++flow->failures;
    } else flow->failures = 0;
    if (flow->station && !x70_wifi_stop(&flow->job, wifi_done, 0, 10000, FM_TimerClock_milliseconds())) {
        await_wifi(STOPPING);
        return;
    }
    if (flow->station) (void)x70_wifi_release(&flow->job);
    reset();
}

static void retire(enum FM_RecFailure failure)
{
    int review = flow->reviewing && flow->produced == flow->consumed + 1;
    flow->reviewing = 0;
    if (!review) FM_RecLink_close();
    int restored = FM_RecPriority_end(&flow->priorities);
    FM_RecFlight_end(restored ? failure : FM_REC_PRIORITY, 0);
    if (failure) {
        flow->diagnostics.last_failure = failure;
        ++flow->dropped;
    } else {
        ++flow->saved;
        /* Restore the idle channel after the last photo. */
        if (flow->produced == flow->consumed + 1) connect_after(3000);
    }
    flow->read_failures = flow->failures = 0;
    __sync_synchronize();
    ++flow->consumed;
    FM_MenuChanged_emit();
    if (!restored) { finish(FM_REC_PRIORITY); return; }
    if (review) {
        flow->state = CLEANUP;
        flow->cleanup_start = FM_TimerClock_milliseconds();
        flow->commands = 0;
        FM_RecIndicator_update(FM_REC_IDLE, 0, 0, 0);
        if (!schedule(0)) finish(FM_REC_OK);
        return;
    }
    if (flow->consumed != flow->produced && flow->station) {
        FM_RecIndicator_update(flow->warning ? flow->warning : FM_REC_CONTACTING, flow->produced - flow->consumed, 0, 0);
        flow->state = LIST;
        schedule(100);
    } else finish(FM_REC_OK);
}

/* SET-UP is a distinct stock mode. Only an explicit connection check can
 * run there. File sends and USB benchmarks still require idle REC. */
static int camera_ready(void)
{
    if (flow->checking) {
        FM_CameraStateSample sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE);
        if ((sample.valid & FM_CAMERA_STATE_MODE) && FM_CameraState_setupMode(sample.values.mode))
            return 1;
    }
    return FM_CameraState_recIdle();
}

static int quiet_now(void)
{
    return camera_ready() && !FM_Cardio_stockBusyBesides(&flow->job) && !FM_Cardio_busy();
}

/* Arm the watchdog before submission. A synchronous completion can move
 * the same work item forward, including before the submit call returns. */
static void submitted(int result, enum FM_RecFailure failure)
{
    if (result) finish(failure);
}

static void begin_attempt(void)
{
    volatile struct FM_RecResult *r = &FM_RecSpeed_result;
    if (!testing()) {
        r->run = r->error = 0;
        r->phase = FM_RUN_NONE;
        for (unsigned i = 0; i < FM_REC_TASKS; ++i) r->priority[i] = 0;
    }
    r->bytes = r->elapsed_ms = r->reads = r->read_ms = r->overlap_reads = 0;
    r->send_calls = r->short_writes = r->send_ms = r->max_send_ms = 0;
    r->send_capacity = r->low_water = r->leased = 0;
    r->waits = r->wait_ms = 0;
    r->actual_read_bytes = 0;
    r->actual_buffers = 1;
    flow->offset = flow->front = 0;
    FM_RecFlight_begin(++flow->diagnostics.attempt, r->run, flow->produced - flow->consumed,
                       flow->run_bytes);
}

static void progress(unsigned bytes)
{
    flow->offset += bytes;
    FM_RecSpeed_result.bytes = flow->offset;
    FM_RecSpeed_result.elapsed_ms = FM_TimerClock_milliseconds() - flow->started;
}

static void measure(void)
{
    while (flow->offset < flow->run_bytes) {
        if (flow->cancel_run || flow->replacing || x70_lifetime_stopping() ||
            flow->produced != flow->consumed || !camera_ready()) {
            flow->cancel_run = 1;
            finish(FM_REC_OK);
            return;
        }
        unsigned left = flow->run_bytes - flow->offset;
        unsigned n = FM_RecSpeed_config.frame_bytes;
        if (n > flow->buffer.bytes) n = flow->buffer.bytes;
        if (n > left) n = left;
        enum FM_RecFailure error = FM_RecLink_sample(flow->buffer.address, n, n == left);
        if (error) { finish(error); return; }
        progress(n);
    }
    finish(FM_REC_OK);
}

/* A trial is a single authenticated connection. No retry and no new
 * association between the start acknowledgment and the last reply. */
static void probe(void)
{
    volatile struct FM_RecIdle *r = &FM_RecIdle_result;
    unsigned now = FM_TimerClock_milliseconds();
    unsigned age = now - flow->started;
    if ((int)age < 0) age = 0;
    r->elapsed_ms = FM_RecSpeed_result.elapsed_ms = age;
    if (flow->cancel_run || flow->replacing || flow->produced != flow->consumed ||
        flow->run_epoch != FM_Cardio_mediaEpoch() || !camera_ready()) {
        flow->cancel_run = 1;
        finish(FM_REC_OK);
        return;
    }
#if FM_REC_BATTERY
    ++flow->worker_wakes;
    if (flow->next_sample && age >= flow->next_sample) {
        battery_sample(age);
        /* Skip missed deadlines. Never report invented samples after a stall. */
        do flow->next_sample += FM_RecBattery.sample_seconds * 1000;
        while (flow->next_sample <= age);
    }
#endif
    if (age >= flow->next_probe) {
        r->link = x70_wifi_link_state();
        FM_RecFlight_sample(1);
        ++r->probes;
        enum FM_RecFailure error = FM_RecLink_probe(flow->pairing, flow->gateway, 1 + 2 * r->probes);
        unsigned delta = FM_TimerClock_milliseconds() - now;
        r->last_rtt_ms = (int)delta < 0 ? 0 : delta;
        if (error) { finish(error); return; }
        ++r->replies;
        if (flow->next_probe == r->seconds * 1000) { finish(FM_REC_OK); return; }
        flow->next_probe = age + r->heartbeat * 1000;
        if (flow->next_probe > r->seconds * 1000) flow->next_probe = r->seconds * 1000;
        if (!schedule(0)) finish(FM_REC_STATUS);
        return;
    }
    unsigned delay = flow->next_probe - age;
#if FM_REC_BATTERY
    if (flow->next_sample && delay > flow->next_sample - age) delay = flow->next_sample - age;
#endif
    if (r->wait_ms) {
        if (delay > r->wait_ms) delay = r->wait_ms;
        ++r->waits;
        /* Any input before a probe means EOF, an error or unsolicited data. */
        if (FM_RecSocket_waitForInput(delay)) { finish(FM_REC_TCP); return; }
        delay = 0;
    }
    if (!schedule(delay)) finish(FM_REC_STATUS);
    else if (flow->cancel_run || flow->replacing || flow->produced != flow->consumed)
        schedule(0);
}

static void start_probe(void)
{
    volatile struct FM_RecIdle *r = &FM_RecIdle_result;
    if (r->power && FM_Wifi_stationPower(r->power - 1)) { finish(FM_REC_POWER); return; }
    enum FM_RecFailure error = FM_RecLink_probe(flow->pairing, flow->gateway, 1);
    if (error) { finish(error); return; }
    if (!FM_RecPriority_end(&flow->priorities)) { finish(FM_REC_PRIORITY); return; }
    FM_Memory_release(flow->buffer);
    flow->buffer.address = 0;
    if (r->hold) {
        if (FM_PowerHold_take()) { finish(FM_REC_POWER); return; }
        flow->held = 1;
    }
    else flow->restore_test_hold = FM_PowerHold_suspendTest();
    flow->started = FM_TimerClock_milliseconds();
#if FM_REC_BATTERY
    flow->worker_wakes = 0;
    flow->next_sample = FM_RecBattery.sample_seconds * 1000;
    battery_sample(0);
#endif
    flow->next_probe = (r->heartbeat ? r->heartbeat : r->seconds) * 1000;
    flow->state = PROBING;
    FM_RecSpeed_result.phase = FM_RUN_SENDING;
    if (!schedule(0)) finish(FM_REC_STATUS);
}

static int allocate_file(void)
{
    flow->read_bytes = FM_RecSpeed_config.read_bytes;
    unsigned count = FM_RecSpeed_config.buffers;
    if (FM_RecBuffers_acquire(&flow->pool, count, flow->read_bytes + 64)) {
        FM_RecSpeed_result.actual_buffers = count;
        FM_RecSpeed_result.leased = 1;
    } else {
        if (!FM_RecBuffers_release(&flow->pool)) return 0;
        if (flow->read_bytes > flow->buffer.bytes - 64)
            flow->read_bytes = flow->buffer.bytes - 64;
    }
    FM_RecSpeed_result.actual_read_bytes = flow->read_bytes;
    return 1;
}

static unsigned char *payload(unsigned index)
{
    unsigned char *p = flow->pool.active ?
        FM_RecBuffers_data(&flow->pool, index) : flow->buffer.address;
    return p ? p + 64 : 0;
}

static unsigned range_bytes(unsigned offset)
{
    unsigned left = flow->file.bytes - offset;
    return left < flow->read_bytes ? left : flow->read_bytes;
}

/* At entry the previous job has completed. Arm before issuing: the storage
 * callback can run synchronously or while TCP still owns the other slot. */
static int start_read(const struct FM_RecPhoto *photo, unsigned offset, unsigned index)
{
    char *data = (char *)payload(index);
    unsigned n = range_bytes(offset);
    if (!data || !n || photo->epoch != FM_Cardio_mediaEpoch()) return 0;
    flow->state = SENDING;
    flow->read_start = FM_TimerClock_milliseconds();
    if (!schedule(41000)) return 0;
    int final = offset + n == flow->file.bytes;
    int refused = !FM_RecSpeed_config.streaming ?
        FM_Cardio_readAt(&flow->job, photo->folder, photo->name, data, n, offset) :
        FM_Cardio_streamOpen(&flow->job) ? FM_Cardio_streamRead(&flow->job, data, n, final) :
        FM_Cardio_streamReadStart(&flow->job, photo->folder, photo->name, data, n, offset, final);
    if (refused) { flow->reading = 0; return 0; }
    ++FM_RecSpeed_result.reads;
    return 1;
}

/* One producer (stock storage callbacks), one consumer (network worker).
 * Keep offset at the last accepted byte. Snapshot the completed range
 * before the other buffer takes ownership of the same job descriptor. */
static void transmit(const struct FM_RecPhoto *photo)
{
    for (;;) {
        unsigned length = range_bytes(flow->offset);
        unsigned char *data = payload(flow->front);
        enum FM_RecFailure error;
        if (!data || flow->job.state != FM_CARDIO_DONE || flow->job.length != (int)length) {
            finish(FM_REC_READ);
            return;
        }
        if (!flow->offset) {
            unsigned char metadata[48];
            int decision;
            if (!FM_RecPhoto_metadata(metadata, photo, flow->file.bytes, data, length)) {
                retire(FM_REC_METADATA);
                return;
            }
            error = FM_RecLink_offer(flow->pairing, flow->gateway, metadata,
                                     flow->produced - flow->consumed, &flow->diagnostics, &decision);
            if (error) { finish(error); return; }
            flow->warning = FM_REC_IDLE;
            if (decision == FM_REC_STORED) { retire(FM_REC_OK); return; }
            FM_MenuChanged_emit();
            FM_RecFlight_stage(FM_STAGE_PAYLOAD);
            flow->started = FM_TimerClock_milliseconds();
        }
        unsigned next = flow->offset + length;
        int ahead = next < flow->file.bytes && flow->pool.count == 2 && quiet_now() &&
                    FM_recAutoSend && !flow->cancel_pending && !flow->replacing;
        if (ahead) {
            if (!start_read(photo, next, flow->front ^ 1u)) { finish(FM_REC_READ); return; }
            if (flow->job.state == FM_CARDIO_BUSY) ++FM_RecSpeed_result.overlap_reads;
        }
        while (length) {
            if (!FM_recAutoSend || flow->cancel_pending || flow->replacing || x70_lifetime_stopping()) {
                finish(FM_REC_OK);
                return;
            }
            unsigned n = FM_RecSpeed_config.frame_bytes;
            if (n > length) n = length;
            /* send() copies into stock-owned packets. Only the consumed
             * prefix is reused for the next frame's delimiter and keys. */
            error = FM_RecLink_send(data, n, flow->offset + n == flow->file.bytes,
                                    flow->produced - flow->consumed);
            if (error) { finish(error); return; }
            data += n;
            length -= n;
            progress(n);
            FM_RecIndicator_update(FM_REC_SENDING, flow->produced - flow->consumed,
                                   flow->offset, flow->file.bytes);
        }
        if (next == flow->file.bytes) {
            struct Ticket *ticket = &flow->tickets[flow->issued++ % QUEUE];
            ticket->photo = *photo;
            ticket->bytes = flow->file.bytes;
            flow->reviewing = FM_RecLink_ticket(ticket->token);
            retire(FM_REC_OK);
            return;
        }
        if (ahead) flow->front ^= 1u;
        else flow->state = READ;
        if (!ahead || flow->reading || !quiet_now() || flow->job.state == FM_CARDIO_BUSY ||
            photo->epoch != FM_Cardio_mediaEpoch() || FM_Cardio_transferPending()) {
            schedule(0);
            return;
        }
    }
}

static int cleanup_allowed(void)
{
    return flow->produced == flow->consumed && FM_recAutoSend && !flow->replacing &&
        !flow->cancel_pending && !x70_lifetime_stopping() &&
        !FM_Cardio_transferPending() && quiet_now();
}

/* No file loan while a dialog is up. Interrupt on a new shot, shutdown,
 * pairing change or media change. Each authenticated token is single-use. */
static void cleanup(void)
{
    unsigned char token[16], digest[32];
    /* Stock's millisecond clock reads up to a tick low while a rollover waits
     * for its interrupt, so a fresh start can lie in the future. */
    int elapsed = (int)(FM_TimerClock_milliseconds() - flow->cleanup_start);
    if (elapsed >= 60000 || !cleanup_allowed()) goto done;
    if (!flow->commands) {
        if (!release_file()) {
            if (schedule(50)) return;
            goto done;
        }
        if (!FM_RecLink_cleanupReady()) goto done;
        flow->commands = 1;
    }
    int command = FM_RecLink_cleanupNext(token, digest);
    if (command < 0) goto done;
    if (command) {
        if (flow->commands++ > QUEUE || !cleanup_allowed()) goto done;
        int erased = 0;
        for (unsigned i = 0; i < flow->issued && i < QUEUE; ++i) {
            struct Ticket *ticket = &flow->tickets[i];
            if (!ticket->bytes || memcmp(ticket->token, token, sizeof token)) continue;
            unsigned bytes = ticket->bytes;
            ticket->bytes = 0;
            /* The file is released and no DMA request owns the block. */
            erased = FM_RecErase_original(&ticket->photo, bytes, digest,
                                          flow->buffer.address, flow->buffer.bytes);
            break;
        }
        if (!FM_RecLink_erased(erased)) goto done;
        flow->cleanup_start = FM_TimerClock_milliseconds();
    }
    if (schedule(0)) return;
done:
    finish(FM_REC_OK);
}

FM_NET_WORKER_JOB(advance);
static int advance(void *context)
{
    const struct FM_RecPhoto *photo = &flow->queue[flow->consumed % QUEUE];
    unsigned char *bytes = flow->buffer.address;
    enum FM_RecFailure failure;
    (void)context;
    if (flow->armed != 1 || x70_lifetime_stopping()) return 0;
    (void)FM_Cardio_busy();
    if (flow->state == DRAINING) { finish(flow->ending); return 0; }
    if (flow->reading || flow->job.state == FM_CARDIO_BUSY) { schedule(50); return 0; }
    if (flow->state == STARTING || flow->state == JOINING || flow->state == STOPPING) {
        if (!wifi_ready()) { await_wifi(flow->state); return 0; }
        if (flow->state == STOPPING) {
            if (flow->wifi_event != X70_WIFI_EVENT_STOPPED) (void)x70_wifi_release(&flow->job);
            reset();
            return 0;
        }
    }
    /* Only the consumer moves the tail. Disabling drops queued references,
     * never SD card files or the saved invitation. Drain outstanding I/O first. */
    if (!FM_recAutoSend) flow->consumed = flow->produced;
    if (flow->state == CLEANUP) { cleanup(); return 0; }
    if (flow->state == PROBING) { probe(); return 0; }
    if (flow->state == LISTENING) {
        /* The phone drives updates. Give shooting and setup the radio back
         * promptly, even if the phone stays silent for hours. */
        if (flow->produced != flow->consumed || !FM_recAutoSend || flow->replacing ||
            flow->run_epoch != FM_Cardio_mediaEpoch() || !FM_WifiLocation_enabled() ||
            FM_WifiHeap_wanted() || !camera_ready()) {
            if (FM_recAutoSend && !flow->replacing && flow->produced == flow->consumed)
                connect_after(3000);
            finish(FM_REC_OK);
            return 0;
        }
        char text[72];
        enum FM_RecLocation result = FM_RecLink_receiveLocation(text);
        if (result == FM_REC_DISABLED || result == FM_REC_UNAVAILABLE) {
            finish(result == FM_REC_DISABLED ? FM_REC_OK : FM_REC_TCP);
            return 0;
        }
        if (result == FM_REC_FIX && FM_recAutoSend && !flow->replacing &&
            !x70_lifetime_stopping() && flow->run_epoch == FM_Cardio_mediaEpoch())
            (void)FM_WifiLocation_publish(text);
        if (!schedule(0)) finish(FM_REC_OK);
        return 0;
    }
    if (flow->standby && flow->consumed != flow->produced) {
        if (flow->run_epoch != FM_Cardio_mediaEpoch()) { finish(FM_REC_OK); return 0; }
        flow->standby = 0;
    }
    if (testing()) {
        if (flow->replacing || flow->cancel_run || flow->run_epoch != FM_Cardio_mediaEpoch() ||
            flow->produced != flow->consumed) {
            flow->cancel_run = 1;
            finish(FM_REC_OK);
            return 0;
        }
    } else if (flow->standby) {
        if (!FM_recAutoSend || flow->replacing || !FM_WifiLocation_enabled() || FM_WifiHeap_wanted() ||
            flow->run_epoch != FM_Cardio_mediaEpoch() || !camera_ready()) {
            if (FM_recAutoSend && !flow->replacing) connect_after(30000);
            finish(FM_REC_OK);
            return 0;
        }
    } else if (canceled() || flow->replacing || flow->consumed == flow->produced ||
               (flow->state == IDLE && FM_WifiHeap_wanted())) {
        finish(FM_REC_OK);
        return 0;
    }
    __sync_synchronize();
    if (!testing() && !flow->standby && photo->epoch != FM_Cardio_mediaEpoch()) {
        ++flow->consumed;
        ++flow->dropped;
        finish(FM_REC_OK);
        return 0;
    }
    if (flow->state == IDLE && !x70_settings_loaded(&save_data_settings)) {
        schedule(500);
        return 0;
    }
    if (!quiet_now() || !FM_Cardio_ready() || FM_Cardio_transferPending()) {
        flow->quiet = 0;
        if (!FM_RecPriority_end(&flow->priorities)) { finish(FM_REC_PRIORITY); return 0; }
        /* Preserve the connection and range during a new shot. A long
         * pause restarts the exchange with fresh challenges. */
        if ((flow->station || flow->checking) && ++flow->paused >= 20) finish(FM_REC_PAUSE_TIMEOUT);
        else if (!testing() && flow->station && FM_RecLink_status(flow->produced - flow->consumed, 1))
            finish(FM_REC_STATUS);
        else schedule(500);
        return 0;
    }
    flow->paused = 0;
    if (flow->state == IDLE && !flow->quiet) { flow->quiet = 1; schedule(250); return 0; }
    if (flow->state == IDLE) {
        begin_attempt();
        /* One block per run: the pairing read, the single-buffer path if
         * capture owns the JPEG slots, and the erase scratch. Every run takes
         * the full block: a photo turns a standby run into a delivery, and
         * a block kept past a pending DMA request serves the next run. Held
         * until the run listens, probes or ends. */
        FM_MEMORY_PLAN(transfer, "rec-delivery/transfer", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES,
                       "rec-delivery", FM_PLAN_DEVICE, TRANSFER_BLOCK, 64, 1);
        if (!flow->buffer.address)
            flow->buffer = FM_PLAN_RESERVE_SESSION(transfer, TRANSFER_BLOCK, FM_MEMORY_DEVICE);
        if (!flow->buffer.address) { finish(FM_REC_BUFFER); return 0; }
        flow->state = PAIRING;
        if (!schedule(41000)) { finish(FM_REC_READ); return 0; }
        submitted(FM_Cardio_read(&flow->job, "FUJIMOD", "RECEIVE.BIN", flow->buffer.address, 192), FM_REC_PAIRING);
        return 0;
    }
    if (flow->state == LIST) {
        /* Closing a stream is asynchronous. Keep the station and this
         * run's receipts while its last SD card request drains. */
        if (!release_file()) {
            if (!schedule(50)) finish(FM_REC_READ);
            return 0;
        }
        begin_attempt();
        FM_RecFlight_joined();
    }
    if (((flow->state == JOINING && flow->wifi_event == X70_WIFI_EVENT_JOINED) ||
         (flow->state >= LIST && flow->state <= MEASURING)) &&
        !FM_RecPriority_begin(&flow->priorities, testing() ? &flow->benchmark_priorities :
                              &FM_RecSpeed_config.priorities, FM_RecSpeed_result.priority)) {
        finish(FM_REC_PRIORITY);
        return 0;
    }
    switch (flow->state) {
    case PAIRING:
        if (flow->job.state != FM_CARDIO_DONE ||
            !FM_RecPairing_decode(&flow->hotspot, bytes, flow->job.length)) {
            if (testing() || flow->standby) finish(FM_REC_PAIRING);
            else retire(FM_REC_PAIRING);
            return 0;
        }
        FM_RecIndicator_update(flow->warning ? flow->warning : FM_REC_CONTACTING, flow->produced - flow->consumed, 0, 0);
        FM_RecPair_observe(&flow->hotspot);
        memcpy(flow->pairing, flow->hotspot.key, 32);
        memset(flow->pairing + 32, 0, 4);
        FM_RecFlight_stage(FM_STAGE_WIFI_START);
        if (x70_wifi_start(&flow->job, wifi_done, 0, 12000, FM_TimerClock_milliseconds())) {
            (void)x70_wifi_release(&flow->job);
            finish(FM_REC_WIFI_START);
            return 0;
        }
        flow->station = 1;
        await_wifi(STARTING);
        return 0;
    case STARTING:
        if (flow->wifi_event != X70_WIFI_EVENT_STARTED) { finish(FM_REC_WIFI_START); return 0; }
        if (flow->checking) {
            flow->check_status = "JOINING WI-FI";
            FM_MenuChanged_emit();
        }
        FM_RecFlight_stage(FM_STAGE_WIFI_JOIN);
        if (x70_wifi_join(&flow->job, flow->hotspot.network, strlen(flow->hotspot.network),
                          X70_WIFI_WPA2, flow->hotspot.password, strlen(flow->hotspot.password),
                          wifi_done, 0, 25000, FM_TimerClock_milliseconds())) {
            finish(FM_REC_WIFI_JOIN);
            return 0;
        }
        await_wifi(JOINING);
        return 0;
    case JOINING:
        if (flow->wifi_event != X70_WIFI_EVENT_JOINED) { finish(FM_REC_WIFI_JOIN); return 0; }
        if (flow->warning == FM_REC_NO_WIFI) {
            flow->warning = FM_REC_IDLE;
            FM_RecIndicator_update(FM_REC_CONTACTING, flow->produced - flow->consumed, 0, 0);
            FM_MenuChanged_emit();
        }
        FM_RecFlight_joined();
        if (flow->trial) { start_probe(); return 0; }
        if (flow->standby) {
            if (!FM_RecLink_ready(flow->pairing, flow->gateway)) { finish(FM_REC_HELLO); return 0; }
            if (!FM_RecPriority_end(&flow->priorities)) { finish(FM_REC_PRIORITY); return 0; }
            FM_Memory_release(flow->buffer);
            flow->buffer.address = 0;
            flow->state = LISTENING;
            if (!schedule(0)) finish(FM_REC_OK);
            return 0;
        }
        if (testing()) {
            if (flow->checking) {
                flow->check_status = "CHECKING PHONE";
                FM_MenuChanged_emit();
            }
            failure = FM_RecLink_measure(flow->pairing, flow->gateway, &flow->diagnostics, flow->run_bytes);
            if (failure) { finish(failure); return 0; }
            /* Never send invitation bytes, image memory or uninitialized RAM. */
            memset(bytes, 0xa5, flow->run_bytes < flow->buffer.bytes ? flow->run_bytes : flow->buffer.bytes);
            FM_RecFlight_stage(FM_STAGE_PAYLOAD);
            flow->started = FM_TimerClock_milliseconds();
            FM_RecSpeed_result.phase = FM_RUN_SENDING;
            flow->state = MEASURING;
            measure();
            return 0;
        }
        flow->state = LIST;
        break;
    case MEASURING:
        measure();
        return 0;
    case LIST:
        /* Another queued photo reuses the existing station. */
        break;
    case LISTED:
        if (flow->job.state != FM_CARDIO_DONE || flow->job.count != 1 ||
            strcmp(photo->name, flow->file.name) || !flow->file.bytes) {
            if (++flow->read_failures >= 4) retire(FM_REC_LIST);
            else finish(FM_REC_LIST);
            return 0;
        }
        FM_RecCurrent.expected = flow->file.bytes;
        FM_RecFlight_stage(FM_STAGE_READ);
        if (!allocate_file()) { finish(FM_REC_BUFFER); return 0; }
        flow->state = READ;
        break;
    case SENDING:
        transmit(photo);
        return 0;
    default: break;
    }
    if (flow->state == LIST) {
        flow->state = LISTED;
        if (!schedule(41000)) { finish(FM_REC_READ); return 0; }
        submitted(FM_Cardio_list(&flow->job, photo->folder, photo->name, &flow->file, 1), FM_REC_LIST);
    } else if (flow->state == READ) {
        if (!start_read(photo, flow->offset, flow->front)) finish(FM_REC_READ);
    }
    return 0;
}

/* Teardown keeps the region until both the storage callbacks and the station
 * service have stopped referring to it. */
static int drain(void *context)
{
    (void)context;
    if (flow->admission != 2 && !__sync_bool_compare_and_swap(&flow->admission, 0, 2)) return 1;
    FM_Work_cancel(&deliver);
    FM_Work_cancel(&standby_work);
    if (FM_RecPair_saving() || fm_net_worker_busy() || flow->job.state == FM_CARDIO_BUSY || FM_Cardio_transferPending()) return 1;
    (void)release_trial_power();
    FM_Poll_cancel(&flow->wlan);
    FM_RecLink_close();
    (void)FM_RecPriority_end(&flow->priorities);
    FM_RecFlight_end(0, 1);
    if (!release_file()) return 1;
    if (flow->station) {
        (void)x70_wifi_poll(FM_TimerClock_milliseconds());
        if (x70_wifi_link_state() != X70_WIFI_LINK_IDLE) {
            (void)x70_wifi_stop(&flow->job, wifi_done, 0, 10000, FM_TimerClock_milliseconds());
            return 1;
        }
    }
    if (flow->buffer.address) FM_Memory_release(flow->buffer);
    flow->buffer.address = 0;
    memset(flow->pairing, 0, sizeof flow->pairing);
    memset(&flow->hotspot, 0, sizeof flow->hotspot);
    return 0;
}

static void prepare(void)
{
    static struct x70_lifetime_drain owner = {0, drain, 0};
    /* The queue, tickets and run state, held from boot to the end of the session. */
    FM_MEMORY_PLAN(state, "rec-delivery/state", FM_PLAN_FEATURE, FM_PLAN_ALL_PHASES, "",
                   FM_PLAN_DEVICE, sizeof(struct Delivery), 64, 1);
    struct FM_MemoryBlock block = FM_PLAN_RESERVE_SESSION(state, sizeof(struct Delivery), FM_MEMORY_DEVICE);
    if (!block.address) return;
    if (x70_lifetime_drain_register(&owner)) {
        FM_Memory_release(block);
        return;
    }
    memset(block.address, 0, sizeof(struct Delivery));
    flow = block.address;
    FM_Poll_init(&flow->wlan, &station_work);
    FM_Critical_publish();
}
FM_ON(FM_BootScreenOn, prepare);
