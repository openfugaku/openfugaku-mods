/* Event-driven boot pacing for the registered SD card loaders. The UI, timer
 * and storage tasks that reach this state run on one core. */
#include "fm_work.h"
#include "fm_input.h"
#include "fm_cardio_events.h"
#include "fm_cardio_pace.h"
#include "fm_cardio_pace_gates.h"
#include "fm_camera_state.h"
#include "fm_event.h"
#include "fm_poll.h"
#include "fm_lifetime_drain.h"
#include "x70_timer_clock.h"

#define PACE_LIMIT_MS 30000u
#define TOTAL_LIMIT_MS 60000u
#define STOCK_QUIET_MS 200u
#define STOCK_POLL_MS 10u
#define MENU_OK_KEY 1u
#define KEY_PHASE_MASK 0xc0u
#define KEY_PRESS 0u
#define KEY_RELEASE 0x80u
#define READ(lvalue) (*(volatile __typeof__(lvalue) *)&(lvalue))

static struct FM_CardioPacer *pacers;
static unsigned int pace_epoch, wake_revision;
static unsigned int seen_revision, yielded_round;
static unsigned int active_elapsed, active_since, active_running;
static unsigned int stock_quiet_since, stock_quiet, stock_waiting, stock_needs_quiet;
static struct x70_lifetime_drain pace_drain;
static void (*pace_schedule_work)(void);

void FM_CardioPace_run(void);
static void total_expired(void);
static void active_expired(void);
static void restart(void);
FM_WORK_DEFINE(pace_work, FM_CardioPace_run, FM_PHASE_MAIN);
FM_WORK_DEFINE(pace_restart, restart, FM_PHASE_MAIN);
FM_WORK_DEFINE(total_deadline, total_expired, FM_PHASE_MAIN);
FM_WORK_DEFINE(active_deadline, active_expired, FM_PHASE_MAIN);
/* FM_POLL_DEFINE places its poll for both cores; everything here runs on one. */
static FM_Poll stock_poll;
static void stock_poll_run(void) { FM_Poll_run(&stock_poll); }
FM_WORK_DEFINE(stock_poll_work, stock_poll_run, FM_PHASE_MAIN);

/* The MENU/OK gate's state: the UI task (filter) and the timer task (pump) share it. */
static volatile int key_held, key_release_pending, key_replaying;
static unsigned int held_since, menu_quiet;
static int menu_was_open;
/* Replay the held MENU/OK press as a press and a release through the UI queue. */
static void replay(void)
{
    key_held = 0;
    key_replaying = 1;
    FM_cardioPaceStatus.replayed_keys++;
    if (FM_CardioPace_sendKey(MENU_OK_KEY) || FM_CardioPace_sendKey(MENU_OK_KEY | KEY_RELEASE))
        key_replaying = 0;
    menu_quiet = FM_TimerClock_milliseconds() + 300u;
}

/* UI task, from lib/menu's key dispatch, before menu routing and stock. */
static int menu_ok_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code != MENU_OK_KEY) return 0;
    phase &= KEY_PHASE_MASK;
    if (READ(key_replaying)) {                  /* our own synthetic pair */
        if (phase == KEY_RELEASE) key_replaying = 0;
        return 0;
    }
    if (phase == KEY_PRESS) {
        FM_cardioPaceStatus.key_presses++;
        if (FM_cardioPaceStatus.state != FM_CARDIO_PACE_RUNNING || READ(key_held) ||
            FM_CardioPace_menuOpen() || !(FM_Cardio_busy() || READ(FM_cardioPublishing)))
            return 0;
        held_since = FM_TimerClock_milliseconds();
        key_release_pending = 1;
        __sync_synchronize();
        key_held = 1;
        (void)FM_Work_scheduleAfter(&pace_work, 5);
        FM_cardioPaceStatus.held_keys++;
        return 1;
    }
    if (READ(key_release_pending)) {            /* repeats and the release of a held press */
        if (phase == KEY_RELEASE) key_release_pending = 0;
        return 1;
    }
    return 0;
}

static void stop(int reason)
{
    if (FM_cardioPaceStatus.state != FM_CARDIO_PACE_RUNNING) return;
    /* The reason first: whoever sees STOPPED (a loader registering, a
     * reader of the status) reads the reason it stopped for. */
    FM_cardioPaceStatus.reason = reason;
    __sync_synchronize();
    FM_cardioPaceStatus.state = FM_CARDIO_PACE_STOPPED;
    if (READ(key_held)) replay();
    FM_Work_cancel(&pace_work);
    FM_Work_cancel(&total_deadline);
    FM_Work_cancel(&active_deadline);
    if (stock_waiting) {
        stock_waiting = 0;
        FM_Poll_cancel(&stock_poll);
    }
}

static void medium_gone(void)
{
    stop(FM_CARDIO_PACE_REMOVED);
    (void)FM_Work_schedule(&pace_restart);      /* the next one may be mounted already */
}

static int pace_quiesce(void *unused)
{
    (void)unused;
    stop(FM_CARDIO_PACE_TEARDOWN);
    return 0;
}

static void schedule_pace_work(void)
{
    (void)FM_Work_schedule(&pace_work);
}

static void pace_init(void)
{
    FM_Poll_init(&stock_poll, &stock_poll_work);
    pace_drain.drain = pace_quiesce;
    if (FM_Work_prepare() && x70_lifetime_drain_register(&pace_drain) == 0)
        pace_schedule_work = schedule_pace_work;
}
FM_ON(FM_BootScreenOn, pace_init);

static void wake_pace(void)
{
    void (*schedule)(void) = READ(pace_schedule_work);
    if (FM_cardioPaceStatus.state == FM_CARDIO_PACE_RUNNING && schedule)
        schedule();
}

static void on_job_completed(const struct FM_CardJobCompleted *event)
{
    (void)event;
    __sync_fetch_and_add(&wake_revision, 1);
    wake_pace();
}
FM_ON(FM_CardJobCompleted, on_job_completed);
static void camera_mode_changed(void)
{
    __sync_fetch_and_add(&wake_revision, 1);
    wake_pace();
}
FM_ON(FM_CameraStateChanged, camera_mode_changed);
/* The loaders read a new SD card through the pump too, not only the first one. */
static void medium_changed(void)
{
    (void)FM_Work_schedule(&pace_restart);
    __sync_fetch_and_add(&wake_revision, 1);
    wake_pace();
}
FM_ON(FM_CardChanged, medium_changed);

static void total_expired(void)
{
    struct FM_CardioPacer *p;
    if (x70_lifetime_stopping()) { stop(FM_CARDIO_PACE_TEARDOWN); return; }
    if (FM_CardioPace_poweringOff()) { stop(FM_CARDIO_PACE_POWER_OFF); return; }
    if (FM_Cardio_mediaEpochSeen() != pace_epoch) { medium_gone(); return; }
    for (p = pacers; p && !p->loading(); p = p->next);
    stop(p ? FM_CARDIO_PACE_LIMIT : FM_CARDIO_PACE_DONE);
}

static void active_expired(void)
{
    unsigned int elapsed = FM_TimerClock_milliseconds() - active_since;
    if (active_running && active_elapsed < PACE_LIMIT_MS &&
        elapsed < PACE_LIMIT_MS - active_elapsed) {
        (void)FM_Work_scheduleAfter(&active_deadline, PACE_LIMIT_MS - active_elapsed - elapsed);
        return;
    }
    wake_pace();
}

/* Called only while stock activity prevents a loader from stepping. */
static int stock_quiet_enough(void)
{
    unsigned int now = FM_TimerClock_milliseconds();
    if (FM_Cardio_stockBusy()) {
        stock_quiet = 0;
        return 0;
    }
    if (!stock_quiet) {
        stock_quiet = 1;
        stock_quiet_since = now;
    }
    return now - stock_quiet_since >= STOCK_QUIET_MS;
}

static void stock_finished(enum FM_PollResult result)
{
    stock_waiting = 0;
    if (result == FM_POLL_DONE) stock_needs_quiet = 0;
    if (result == FM_POLL_DONE || result == FM_POLL_TIMED_OUT) wake_pace();
}

/* Runs on the timer task. One invocation steps at most one loader. */
void FM_CardioPace_run(void)
{
    struct FM_CardioPaceStatus *s = &FM_cardioPaceStatus;
    struct FM_CardioPacer *p;
    unsigned int now, elapsed;
    int status;
    if (s->state != FM_CARDIO_PACE_RUNNING) return;
    s->periods++;
    if (seen_revision != READ(wake_revision)) {
        seen_revision = READ(wake_revision);
        s->last = 0;
        yielded_round = 0;
    }
    if (x70_lifetime_stopping()) { stop(FM_CARDIO_PACE_TEARDOWN); return; }
    if (FM_CardioPace_poweringOff()) { stop(FM_CARDIO_PACE_POWER_OFF); return; }
    if (FM_Cardio_mediaEpochSeen() != pace_epoch) { medium_gone(); return; }
    for (p = pacers; p && !p->loading(); p = p->next);
    if (!p) {
        /* The SD card is not ready yet, so no loader has begun its boot query.
         * Stay running until an SD card event or the active deadline decides. */
        if (!FM_Cardio_ready()) { s->waits_mode++; return; }
        stop(FM_CARDIO_PACE_DONE);
        return;
    }

    now = FM_TimerClock_milliseconds();
    if (READ(key_held)) {
        if (!(FM_Cardio_busy() || READ(FM_cardioPublishing)) || now - held_since >= 500u)
            replay();
        s->waits_menu++;
        (void)FM_Work_scheduleAfter(&pace_work, 5);
        return;
    }
    {
        int open = FM_CardioPace_menuOpen();
        if (open != menu_was_open) { menu_was_open = open; menu_quiet = now + 300u; }
    }
    if (menu_quiet && (int)(menu_quiet - now) > 0) {
        s->waits_menu++;
        (void)FM_Work_scheduleAfter(&pace_work, menu_quiet - now);
        return;
    }
    menu_quiet = 0;
    if (!FM_CameraState_recIdle()) {
        if (active_running) {
            elapsed = now - active_since;
            active_elapsed += elapsed;
            active_running = 0;
            FM_Work_cancel(&active_deadline);
        }
        if (stock_waiting) {
            stock_waiting = 0;
            stock_quiet = 0;
            FM_Poll_cancel(&stock_poll);
        }
        s->waits_mode++;
        return;
    }
    if (active_running) {
        elapsed = now - active_since;
        if (elapsed >= PACE_LIMIT_MS - active_elapsed) {
            stop(FM_CARDIO_PACE_LIMIT);
            return;
        }
    } else {
        if (active_elapsed >= PACE_LIMIT_MS) { stop(FM_CARDIO_PACE_LIMIT); return; }
        active_since = now;
        active_running = 1;
        status = FM_Work_scheduleAfter(&active_deadline, PACE_LIMIT_MS - active_elapsed);
        if (status < 0) { s->start_error = status; stop(FM_CARDIO_PACE_START_FAILED); return; }
    }
    s->active_periods = (active_elapsed + now - active_since) / 5u;
    if (FM_Cardio_busy() || READ(FM_cardioPublishing)) { s->waits_busy++; return; }
    if (stock_waiting) { s->waits_stock++; return; }
    if (FM_Cardio_stockBusy()) {
        stock_needs_quiet = 1;
        stock_quiet = 0;
    }
    if (stock_needs_quiet) {
        s->waits_stock++;
        stock_waiting = 1;
        status = FM_Poll_start(&stock_poll, stock_quiet_enough, STOCK_POLL_MS,
                               PACE_LIMIT_MS - active_elapsed - (now - active_since), stock_finished);
        if (status < 0) { stock_waiting = 0; s->start_error = status; stop(FM_CARDIO_PACE_START_FAILED); }
        return;
    }
    if (!FM_Cardio_ready()) {
        if (FM_Cardio_mediaEpochSeen() != pace_epoch) medium_gone();
        else s->waits_mode++;
        return;
    }
    if (FM_Cardio_mediaEpochSeen() != pace_epoch) { medium_gone(); return; }
    if (s->last && READ(FM_cardioJobs) == s->last_jobs) {
        for (p = s->last->next; p && !p->loading(); p = p->next);
        if (!p) {
            /* A parse-only step may prepare the next request. Give each
             * loading pacer one more turn, but never poll a blocked gate. */
            if (yielded_round++) return;
            for (p = pacers; p && !p->loading(); p = p->next);
            if (!p) return;
        }
    }
    s->last = p;
    s->last_jobs = READ(FM_cardioJobs);
    s->steps++;
    p->tick();
    /* A step without a request can finish this loader or yield to the next. */
    if (READ(FM_cardioJobs) == s->last_jobs) wake_pace();
}

static int run_pump(void)
{
    int status;
    active_elapsed = 0;
    active_running = 0;
    yielded_round = 0;
    FM_cardioPaceStatus.last = 0;
    FM_cardioPaceStatus.reason = 0;
    pace_epoch = FM_Cardio_mediaEpoch();
    FM_cardioPaceStatus.state = FM_CARDIO_PACE_RUNNING;
    status = FM_Work_scheduleAfter(&total_deadline, TOTAL_LIMIT_MS);
    if (status >= 0) status = FM_Work_schedule(&pace_work);
    if (status < 0) {
        FM_cardioPaceStatus.start_error = status;
        stop(FM_CARDIO_PACE_START_FAILED);
    }
    return status;
}

/* The pump stopped for the last medium; this one's loaders start over. Their
 * own tick notices the new medium, and only then do they report loading. */
static void restart(void)
{
    struct FM_CardioPacer *p;
    if (FM_cardioPaceStatus.state != FM_CARDIO_PACE_STOPPED || x70_lifetime_stopping() ||
        FM_CardioPace_poweringOff() || !FM_cardState().mounted ||
        FM_Cardio_mediaEpochSeen() == pace_epoch)
        return;
    for (p = pacers; p; p = p->next) p->tick();
    (void)run_pump();
}

static int add_pacer(struct FM_CardioPacer *pacer)
{
    struct FM_CardioPacer **at = &pacers;
    struct FM_CardioPacer *p;
    int status;
    if (!pacer || !pacer->loading || !pacer->tick) return -22;
    for (p = pacers; p; p = p->next)
        if (p == pacer) return 0;
    while (*at && (*at)->order <= pacer->order) at = &(*at)->next;
    pacer->next = *at;
    *at = pacer;
    __sync_fetch_and_add(&wake_revision, 1);
    if (FM_cardioPaceStatus.state == FM_CARDIO_PACE_STOPPED) {
        /* A boot loader may register after the pump already found no work.
         * Let that loader have the pump too instead of leaving it to the
         * stock timers. Other stop reasons still end the boot load. */
        if (FM_cardioPaceStatus.reason != FM_CARDIO_PACE_DONE) return 1;
        FM_cardioPaceStatus.state = FM_CARDIO_PACE_IDLE;
    } else if (FM_cardioPaceStatus.state == FM_CARDIO_PACE_IDLE)
        (void)FM_Input_keyFilterRegister(menu_ok_filter);
    status = FM_cardioPaceStatus.state == FM_CARDIO_PACE_IDLE ? run_pump() : FM_Work_schedule(&pace_work);
    return status < 0 ? status : 0;
}

static void pacer_added(const struct FM_CardioPacerAdded *added)
{
    *added->status = add_pacer(added->pacer);
}
FM_ON(FM_CardioPacerAdded, pacer_added);
