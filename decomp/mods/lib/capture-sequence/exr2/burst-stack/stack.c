#include "x70mod.h"
#include "x70_record_frame_average.h"
#include "x70_record_plane_pool.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_record_frame_sink.h"
#include "x70_record_rendering.h"
#include "drivers/sdhc/sdhc_command_state.h"
#include "registration.h"
#include "fm_burst_window.h"
#include "../../include/fm_burst_stack.h"
#include "../../include/fm_shooting_requests.h"

extern void dispatch_get_ticks(int *);
extern int ui_category_code_bit_is_set(unsigned int);
extern void s54hx_finish_capture_completion(void);
extern void profile_configure_secondary_operations(void);
extern unsigned char storage_get_drive_presence(int);
extern int ui_rec_abort(void);
extern int ui_rec_s1off_candidate(void);
extern int ui_rec_continuous_candidate(void);
extern unsigned int ui_allocate_event_token(unsigned int);

#define STREAM_PLANES 9
#define STREAM_ROW_BYTES 9792u
#define STREAM_ROWS 3264u
#define STREAM_BYTES (STREAM_ROW_BYTES * STREAM_ROWS)
#define STREAM_CAPACITY FM_BURST_STACK_CAPACITY

/* Native OS ticks are 10 ms. These bounds keep a broken producer from
 * holding the recording owner indefinitely; they do not define exposure. */
#define STREAM_FIRST_READOUT_TICKS (FM_BURST_START_LIMIT_MS/10u)
#define STREAM_CARRIER_GRACE_TICKS (FM_BURST_NEXT_LIMIT_MS/10u)
#define STREAM_STOP_GRACE_TICKS 500u
#define STREAM_DRAIN_GRACE_TICKS (FM_BURST_DRAIN_LIMIT_MS/10u)
#define STREAM_SAVE_GRACE_TICKS 1000u

X70_SHARED static struct FM_BurstWindow window;
X70_SHARED static struct x70_record_plane_pool pool;
X70_SHARED static struct x70_record_frame_average stack;
X70_SHARED static struct x70_image_plane planes[STREAM_PLANES];
X70_SHARED static unsigned int active, stopping, cancelled;
X70_SHARED static int hold;
X70_SHARED static unsigned int rendering;
/* UI events are issued by the UI task through the feature's input owner. */
/* 0 once the end of production is reported. */
static int completions = -115;
static int (*send_key)(unsigned int event);
X70_SHARED struct FM_BurstStackObservation FM_BurstStack_observation;

static unsigned int ticks(void)
{
    int value;
    dispatch_get_ticks(&value);
    return (unsigned int)value;
}

static void progress(unsigned int now)
{
    FM_BurstStack_observation.last_progress_tick = now;
}

static int timeout(unsigned int stage)
{
    if (!FM_BurstStack_observation.error)
        FM_BurstStack_observation.error = -110;
    if (!FM_BurstStack_observation.timeout_stage)
        FM_BurstStack_observation.timeout_stage = stage;
    stopping = 1;
    return FM_BurstStack_observation.error;
}

static int retained(void *unused)
{
    (void)unused;
    return active || pool.lease_count ? X70_LIFETIME_BUSY : 0;
}

/* This is a native readout notification, not a sensor integration boundary.
 * Keep its identity explicit so hardware qualification can replace the
 * clock adapter without silently relabeling a JPEG/processing timestamp. */
static void readout(void)
{
    if (active && !cancelled) {
        unsigned int now = ticks();
        FM_BurstWindow_open(&window, now);
        FM_BurstStack_observation.first_readout = window.first;
        __sync_synchronize();
        FM_BurstStack_observation.clock_started = 1;
        progress(now);
        __sync_synchronize();
        FM_BurstStack_observation.readout_count = window.opened;
    }
    profile_configure_secondary_operations();
}
FM_HOOK_CALL(s54hx_finish_capture_completion,profile_configure_secondary_operations,1,readout);

static int finish(void *unused, const struct x70_record_frame_event *event)
{
    int status, held;
    (void)unused;
    status = x70_record_plane_pool_check(&pool);
    if (status) return FM_BurstStack_observation.error = status;
    /* Refuse an uncorrelated processing event rather than using its callback
     * arrival time as a substitute for the native readout clock. */
    held = event->sequence ? FM_BurstWindow_holds(&window, event->sequence - 1) : -116;
    if (held < 0) return FM_BurstStack_observation.error = held;
    if (!held) {
        FM_BurstStack_observation.final_container = event->sequence;
        FM_BurstStack_observation.carrier_tick = ticks();
        progress(FM_BurstStack_observation.carrier_tick);
        stopping = 1;
        return X70_RECORD_FRAME_SAVE_PREFIX;
    }
    if (stack.average.frames >= STREAM_CAPACITY) return FM_BurstStack_observation.error = -28;
    return X70_RECORD_FRAME_CONTINUE;
}

static int release_planes(void);
bool FM_BurstStack_supported(void) { return true; }
int FM_BurstStack_storageStatus(void)
{
    /* Stock drive C is the SD card. Its controller's completed initialization
     * result establishes writable storage even in an internal settings context. */
    int result;
    if (storage_get_drive_presence('C') != 0) return -123;
    if (sdhc_initialization_state.complete != 1) return -5;
    result = sdhc_initialization_state.result;
    return result == 2 ? 0 : result == 3 ? -30 : -5;
}

static int reserve_planes(void)
{
    /* Physical byte limits match the already qualified idle-REC collector:
     * exclude the lower 128 MiB and stop at the 512 MiB DRAM boundary. */
    const struct x70_record_memory_limits limits = {128u << 20, 512u << 20, 0, 0};
    const unsigned int budget[3] = {1, 1, 2};
    unsigned int i;
    int status;
    if (active || pool.lease_count) return -16;
    hold = x70_lifetime_hold(retained, 0);
    if (hold < 0) return hold;
    status = x70_record_plane_pool_reserve_budget(&pool, STREAM_PLANES,
        STREAM_BYTES, &limits, budget);
    if (status) {
        if (!pool.lease_count) {x70_lifetime_release(hold);hold = 0;}
        return FM_BurstStack_observation.error = status > 0 ? -12 : status;
    }
    status = FM_BurstStack_registrationReserve();
    if (status) {
        (void)x70_record_plane_pool_release(&pool);
        if (!pool.lease_count) {x70_lifetime_release(hold);hold = 0;}
        return FM_BurstStack_observation.error = status;
    }
    for (i = 0; i < STREAM_PLANES; ++i)
        planes[i] = (struct x70_image_plane){pool.planes[i].address,
            pool.planes[i].bytes, STREAM_ROW_BYTES, STREAM_ROW_BYTES, STREAM_ROWS, 0};
    FM_BurstStack_observation.error = 0;
    FM_BurstStack_observation.owned_leases=pool.lease_count;
    return 0;
}

/* Reserve the complete native streaming working set before S1 starts. */
int FM_BurstStack_reserve(unsigned int generation)
{
    int status = completions ? completions : FM_BurstStack_registrationReset();
    if (status) return status;
    status = reserve_planes();
    if (!status) status = x70_record_rendering_begin(generation);
    if (!status) {
        rendering = generation;
        return 0;
    }
    {
        const int released = release_planes();
        return released ? released : status;
    }
}

int FM_BurstStack_start(unsigned int duration_ms, int align, int (*send)(unsigned int event))
{
    int status;
    if (active || !pool.plane_count || !duration_ms || duration_ms > 30000 ||
        (align != 0 && align != 1)) return -22;
    status = FM_BurstStack_registrationReset();
    if (status) return FM_BurstStack_observation.error = status;
    send_key = send;
    FM_BurstStack_observation.first_readout = FM_BurstStack_observation.clock_started = FM_BurstStack_observation.readout_count = FM_BurstStack_observation.final_container = 0;
    stopping = cancelled = FM_BurstStack_observation.stop_sent = FM_BurstStack_observation.release_ack = FM_BurstStack_observation.producer_done = FM_BurstStack_observation.producer_seen = FM_BurstStack_observation.producer_token = 0;
    FM_BurstStack_observation.start_tick = FM_BurstStack_observation.last_progress_tick = ticks();
    FM_BurstStack_observation.stop_tick = FM_BurstStack_observation.carrier_tick = 0;
    FM_BurstStack_observation.saved_sequence = FM_BurstStack_observation.published_count = FM_BurstStack_observation.timeout_stage = FM_BurstStack_observation.completion_token = 0;
    FM_BurstStack_observation.duration_ticks = (duration_ms + 9) / 10;
    {
        /* Every frame that starts in the window counts, and the first after it
         * carries the average. */
        const struct FM_BurstTiming timing = {.duration = FM_BurstStack_observation.duration_ticks};
        FM_BurstWindow_begin(&window, &timing, FM_BurstStack_observation.readouts, STREAM_CAPACITY + 1);
    }
    status = x70_record_frame_average_begin(&stack, &planes[0], &planes[1],
        STREAM_PLANES - 1, STREAM_CAPACITY, finish, 0,
        align ? FM_BurstStack_registerFrame : 0);
    if (status) return FM_BurstStack_observation.error = status;
    FM_BurstStack_observation.error = 0;
    __sync_synchronize();
    active = 1;
    return 0;
}

int FM_BurstStack_cancel(int reason)
{
    if (!active || reason > 0) return -22;
    if (stack.finalized) return -16;
    {
        int status = x70_record_frame_average_cancel(&stack);
        if(status)return status;
    }
    FM_BurstStack_observation.error = reason ? reason : -125;
    cancelled = stopping = 1;
    return 0;
}

int FM_BurstStack_abortUnstarted(int reason)
{
    int status;
    if (!active || FM_BurstStack_observation.producer_token ||
        FM_BurstStack_observation.readout_count) return -16;
    status = x70_record_frame_average_cancel(&stack);
    if (status) return status;
    status = x70_record_frame_average_end(&stack);
    if (status) return status;
    active = 0;
    status = release_planes();
    if (status) return status;
    FM_BurstStack_observation.error = reason < 0 ? reason : -5;
    return 0;
}

int FM_BurstStack_poll(void)
{
    int status;
    unsigned int now, saved;
    FM_BurstStack_observation.accepted=stack.accepted;
    if (!active) return FM_BurstStack_observation.error ? FM_BurstStack_observation.error : 1;
    now = ticks();
    if(FM_BurstStack_observation.producer_token && ui_category_code_bit_is_set(FM_BurstStack_observation.producer_token & 0xffff0000u))FM_BurstStack_observation.producer_seen=1;
    status = x70_record_frame_sink_status();
    FM_BurstStack_observation.pending = x70_record_frame_sink_pending();
    if (status) {if (!FM_BurstStack_observation.error) FM_BurstStack_observation.error = status;stopping = 1;}
    if (!FM_BurstStack_observation.clock_started &&
        now - FM_BurstStack_observation.start_tick > STREAM_FIRST_READOUT_TICKS) {
        (void)timeout(1);
        (void)x70_record_frame_average_cancel(&stack);
    }
    if (FM_BurstStack_observation.clock_started && stopping &&
        !FM_BurstStack_observation.final_container &&
        now - FM_BurstStack_observation.first_readout >
        FM_BurstStack_observation.duration_ticks + STREAM_CARRIER_GRACE_TICKS) {
        (void)timeout(2);
        (void)x70_record_frame_average_cancel(&stack);
    }
    /* Do not stop at the deadline before a final carrier exists. Any later
     * carrier is excluded by SAVE_PREFIX and completely overwritten before
     * native derivatives, so it cannot contribute scene pixels. */
    if (stopping && !FM_BurstStack_observation.stop_sent) {
        /* This is the same native REC abort request used by the continuous
         * S2-release action. Key delivery alone does not stop its producer. */
        status = ui_rec_abort();
        if (!status) status = send_key(0x88);
        if (!status) status = send_key(0x87);
        if (status) return status;
        FM_BurstStack_observation.stop_sent = 1;
        FM_BurstStack_observation.stop_tick = now;
        progress(now);
    }
    if (FM_BurstStack_observation.stop_sent && !FM_BurstStack_observation.producer_done &&
        now - FM_BurstStack_observation.stop_tick > STREAM_STOP_GRACE_TICKS)
        (void)timeout(3);
    if (!FM_BurstStack_observation.stop_sent || !stopping || !FM_BurstStack_observation.producer_done) return 0;
    if(!FM_BurstStack_observation.release_ack) {
        status=ui_rec_s1off_candidate();
        if(status)return status;
        FM_BurstStack_observation.release_ack=1;
        progress(now);
        return 0;
    }
    if ((FM_ShootingRequests_state() & (FM_ShootingState_NOT_SHOOTING | FM_ShootingState_CHANGING |
            FM_ShootingState_HALF_PRESS | FM_ShootingState_HALF_RELEASE | FM_ShootingState_SETTINGS |
            FM_ShootingState_FRAME | FM_ShootingState_CAPTURE)) ||
        x70_record_frame_sink_pending() || FM_BurstStack_registrationRetained()) {
        if (FM_BurstStack_observation.release_ack &&
            now - FM_BurstStack_observation.last_progress_tick > STREAM_DRAIN_GRACE_TICKS)
            (void)timeout(4);
        return FM_BurstStack_observation.error ? FM_BurstStack_observation.error : 0;
    }
    FM_BurstStack_observation.saved_sequence = x70_record_frame_sink_saved_sequence();
    FM_BurstStack_observation.published_count = x70_record_frame_sink_saved_count();
    if (!FM_BurstStack_observation.final_container && !cancelled &&
        !FM_BurstStack_observation.error)
        FM_BurstStack_observation.error = -5;
    if (FM_BurstStack_observation.final_container &&
        FM_BurstStack_observation.saved_sequence != FM_BurstStack_observation.final_container) {
        if (!FM_BurstStack_observation.error) FM_BurstStack_observation.error = -5;
        if (now - FM_BurstStack_observation.carrier_tick > STREAM_SAVE_GRACE_TICKS)
            (void)timeout(5);
        else return FM_BurstStack_observation.error;
    }
    status = x70_record_frame_average_end(&stack);
    if (status) return status;
    active = 0;
    return FM_BurstStack_observation.error ? FM_BurstStack_observation.error : 1;
}

static int release_planes(void)
{
    int status;
    if (active || stack.active || FM_BurstStack_registrationRetained()) return -16;
    status = FM_BurstStack_registrationRelease();
    if (status) return FM_BurstStack_observation.error = status;
    status = x70_record_plane_pool_release(&pool);
    if (status) return FM_BurstStack_observation.error = status;
    FM_BurstStack_observation.owned_leases=pool.lease_count;
    if (hold > 0) {x70_lifetime_release(hold);hold = 0;}
    return 0;
}
int FM_BurstStack_release(void)
{
    int status = release_planes();
    if (status || !rendering) return status;
    status = x70_record_rendering_end(rendering);
    if (!status) rendering = 0;
    return status;
}
bool FM_BurstStack_retained(void) { return FM_BurstStack_registrationRetained() != 0; }
unsigned int FM_BurstStack_frames(void) { return stack.accepted; }
bool FM_BurstStack_active(void) { return active != 0; }
bool FM_BurstStack_stopping(void) { return stopping != 0; }
bool FM_BurstStack_saving(void) { return active && stack.finalized; }
bool FM_BurstStack_timedOut(void) { return FM_BurstStack_observation.timeout_stage != 0; }

unsigned int FM_BurstStack_elapsedMs(void)
{
    return FM_BurstStack_observation.clock_started ? FM_BurstWindow_elapsed(&window,ticks())*10 : 0;
}

void FM_BurstStack_keysReleased(void) { if(active && stopping)FM_BurstStack_observation.release_ack=1; }

/* Continuous capture retains its UI context token after the terminal REC
 * notification. 0x840, with this exact burst token, ends production; token
 * liveness alone would wait for retained review state forever. */
static void producer_completed(unsigned int token)
{
    if (!active || !token) return;
    FM_BurstStack_observation.completion_token = token;
    if (token == FM_BurstStack_observation.producer_token) {
        FM_BurstStack_observation.producer_done = 1;
        progress(ticks());
    }
}

static unsigned int capture_token(unsigned int category)
{
    unsigned int token=ui_allocate_event_token(category);
    if(active && !FM_BurstStack_observation.producer_token) {
        FM_BurstStack_observation.producer_token=token;
        if (token == FM_BurstStack_observation.completion_token) {
            FM_BurstStack_observation.producer_done=1;
            progress(ticks());
        }
    }
    return token;
}
FM_HOOK_CALL(ui_rec_continuous_candidate,ui_allocate_event_token,1,capture_token);

static void (*previous_observer)(unsigned int, unsigned int, unsigned int);
static void observe(unsigned int code, unsigned int token, unsigned int phase)
{
    if (code == 0x840 || code == 0x816 || code == 0x829) producer_completed(token);
    if (previous_observer) previous_observer(code, token, phase);
}
static void initialize(void)
{
    previous_observer = x70_menu_input_observer;
    completions = x70_stock_store(&x70_menu_input_observer, (unsigned int)observe);
}
FM_ON(FM_BootScreenOn, initialize);
