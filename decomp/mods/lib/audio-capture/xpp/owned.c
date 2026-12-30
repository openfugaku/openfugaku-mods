#include "owned.h"

#include <stdint.h>
#include <string.h>

#include "gen/audio_capture_xpp_target.generated.h"
#include "fm_caches.h"
#include "x70_lifetime.h"
#include "fm_hook.h"

#pragma GCC target("general-regs-only")

typedef void (*sound_callback)(void);

struct sound_open_request {
    unsigned char profile, format, input, reserved;
    const sound_callback *wave_callbacks;
    sound_callback result;
};

struct wave_descriptor {
    int16_t *samples;
    unsigned frames, tag;
};

struct sound_submit_request {
    unsigned channel;
    const struct wave_descriptor *descriptors;
    unsigned count;
    sound_callback result;
};

_Static_assert(sizeof(struct sound_open_request) == 12, "SOUND open request layout");
_Static_assert(sizeof(struct sound_submit_request) == 16, "SOUND submit request layout");
_Static_assert(sizeof(struct wave_descriptor) == 12, "WAVE descriptor layout");

extern int sound_capture_open(const struct sound_open_request *);
extern int sound_capture_submit(const struct sound_submit_request *);
extern int sound_capture_stop(unsigned channel, unsigned drain);
extern int sound_capture_close(sound_callback);
extern int dispatch_delay_request(int delay);
extern unsigned dispatch_current_task(void);
extern volatile unsigned char sound_capture_state, wave_capture_state;
extern volatile unsigned char wave_input_driver_state, stock_beep_state;
extern volatile unsigned char input_record_mode, movie_drive, ui_mode, ui_mode_pending;
extern volatile unsigned char ui_mode_previous;
extern volatile uint32_t wave_capture_complete, wave_capture_queued;

#define CHUNK_BYTES (FM_CAPTURE_CHUNK_FRAMES * 2u * sizeof(int16_t))
#define DMA_ALIGNMENT 64u
#define RING_MASK (AUDIO_CAPTURE_XPP_AUDIO_RING_DEPTH - 1u)
#define WAIT_ATTEMPTS 50u
#define DRAIN_ATTEMPTS 150u
#define CALLBACK_PENDING 1
#define INITIAL_DESCRIPTORS 2u
#define SLOT_FREE 0u
#define SLOT_COMPLETE 1u
#define SLOT_QUEUED 2u
#define SLOT_FAILED 3u

static void *allocation, *retired;
static struct wave_descriptor FM_capture_descriptors[FM_CAPTURE_BUFFER_COUNT];
static unsigned cursor, buffer_index, next_index, sent;
static unsigned requests, acknowledged, posting_refill, slots[FM_CAPTURE_BUFFER_COUNT];
static int close_posted, channel_stopped;
static int active;
static unsigned owned_lock;
static unsigned owns_engine __attribute__((used));
static unsigned beep_dispatching;
static int rec_context(void);
static int close_result;

static void __attribute__((used)) ignore_result(void) {}
FM_ALIGNED_CALLBACK(FM_capture_ignore, ignore_result)

static void __attribute__((used)) receive_submit(void)
{
    __atomic_add_fetch(&acknowledged, 1, __ATOMIC_RELEASE);
}
FM_ALIGNED_CALLBACK(FM_capture_submitted, receive_submit)

static int submit(unsigned index, unsigned count)
{
    const struct sound_submit_request request = {
        .descriptors = &FM_capture_descriptors[index], .count = count,
        .result = FM_capture_submitted,
    };
    __atomic_add_fetch(&requests, 1, __ATOMIC_RELAXED);
    if (sound_capture_submit(&request)) {
        __atomic_sub_fetch(&requests, 1, __ATOMIC_RELAXED);
        return -1;
    }
    const unsigned prior = __atomic_load_n(&sent, __ATOMIC_RELAXED);
    __atomic_store_n(&sent, (prior + count) & RING_MASK, __ATOMIC_RELAXED);
    return 0;
}

static void __attribute__((used)) receive_pcm(unsigned tag, unsigned status)
{
    if (!tag || tag > FM_CAPTURE_BUFFER_COUNT)
        return;

    /* WAVE keeps two descriptors at the driver. Post a replacement from the
     * stock completion context while one is still in flight. UI owns completed
     * slots until it has copied them and explicitly given them back. */
    __atomic_add_fetch(&posting_refill, 1, __ATOMIC_SEQ_CST);
    if (!status && __atomic_load_n(&active, __ATOMIC_SEQ_CST)) {
        if (__atomic_load_n(&slots[next_index], __ATOMIC_ACQUIRE) != SLOT_FREE) {
            status = 1;
        } else {
            __atomic_store_n(&slots[next_index], SLOT_QUEUED, __ATOMIC_RELAXED);
            if (submit(next_index, 1)) {
                __atomic_store_n(&slots[next_index], SLOT_FREE, __ATOMIC_RELAXED);
                status = 1;
            } else {
                next_index = (next_index + 1u) % FM_CAPTURE_BUFFER_COUNT;
            }
        }
    }
    __atomic_store_n(&slots[tag - 1], status ? SLOT_FAILED : SLOT_COMPLETE, __ATOMIC_RELEASE);
    __atomic_sub_fetch(&posting_refill, 1, __ATOMIC_SEQ_CST);
}
FM_ALIGNED_CALLBACK(FM_capture_pcm_complete, receive_pcm)

static void __attribute__((used)) receive_close(int result)
{
    __atomic_store_n(&close_result, result, __ATOMIC_RELEASE);
}
FM_ALIGNED_CALLBACK(FM_capture_closed, receive_close)

static const sound_callback FM_capture_wave_callbacks[] __attribute__((aligned(8))) = {
    FM_capture_pcm_complete, FM_capture_ignore, FM_capture_ignore, FM_capture_ignore,
};

static int submits_drained(void)
{
    return !__atomic_load_n(&posting_refill, __ATOMIC_SEQ_CST) &&
           __atomic_load_n(&acknowledged, __ATOMIC_ACQUIRE) ==
           __atomic_load_n(&requests, __ATOMIC_RELAXED) &&
           wave_capture_queued == __atomic_load_n(&sent, __ATOMIC_RELAXED);
}

static int lock_owned(unsigned tries)
{
    while (!__sync_bool_compare_and_swap(&owned_lock, 0, 1)) {
        if (!tries--)
            return -1;
        dispatch_delay_request(1);
    }
    return 0;
}

static int stop_locked(void)
{
    if (!allocation)
        return 0;
    __atomic_store_n(&active, 0, __ATOMIC_SEQ_CST);
    if (!close_posted) {
        for (unsigned i = 0; sound_capture_state != 3 && i < WAIT_ATTEMPTS; ++i)
            dispatch_delay_request(1);
        if (sound_capture_state != 3)
            return -1;
        /* Earlier accepted submit messages must reach WAVE before the
         * terminal driver-state observation can certify quiescence. */
        for (unsigned i = 0; !submits_drained() && i < WAIT_ATTEMPTS; ++i)
            dispatch_delay_request(1);
        if (!submits_drained())
            return -1;
        if (!channel_stopped && wave_input_driver_state) {
            if (sound_capture_stop(0, 0))
                return -1;
            channel_stopped = 1;
        }
        /* WAVE's close only drops driver handles. The receive stop ISR
         * publishes zero after the final DMA segment and driver teardown. */
        for (unsigned i = 0; wave_input_driver_state && i < DRAIN_ATTEMPTS; ++i)
            dispatch_delay_request(1);
        if (wave_input_driver_state)
            return -1;
        __atomic_store_n(&close_result, CALLBACK_PENDING, __ATOMIC_RELAXED);
        if (sound_capture_close(FM_capture_closed))
            return -1;
        close_posted = 1;
    }
    for (unsigned i = 0; i < WAIT_ATTEMPTS &&
         (__atomic_load_n(&close_result, __ATOMIC_ACQUIRE) == CALLBACK_PENDING ||
          sound_capture_state != 1 || wave_capture_state != 1); ++i)
        dispatch_delay_request(1);
    /* Keep DMA storage pinned if the stock close cannot be confirmed. */
    if (__atomic_load_n(&close_result, __ATOMIC_ACQUIRE) || sound_capture_state != 1 || wave_capture_state != 1)
        return -1;
    retired = allocation;
    allocation = NULL;
    __atomic_store_n(&owns_engine, 0, __ATOMIC_RELEASE);
    return 0;
}

static void free_retired(void)
{
    /* The lifetime registry is owned by the UI caller. A stock task that
     * preempts capture can retire DMA, leaving release to the next UI call. */
    if (retired && dispatch_current_task() == AUDIO_CAPTURE_XPP_AUDIO_UI_TASK) {
        x70_free(retired);
        retired = NULL;
    }
}

static int start_locked(void)
{
    free_retired();
    if (allocation)
        return active ? 0 : -1;
    if (sound_capture_state != 1 || wave_capture_state != 1 ||
        wave_capture_complete || wave_capture_queued || stock_beep_state > 1 ||
        __atomic_load_n(&beep_dispatching, __ATOMIC_ACQUIRE))
        return -1;

    allocation = x70_malloc(CHUNK_BYTES * FM_CAPTURE_BUFFER_COUNT + DMA_ALIGNMENT - 1u);
    if (!allocation)
        return -1;
    uintptr_t aligned = ((uintptr_t)allocation + DMA_ALIGNMENT - 1u) & ~(uintptr_t)(DMA_ALIGNMENT - 1u);
    for (unsigned i = 0; i < FM_CAPTURE_BUFFER_COUNT; ++i) {
        FM_capture_descriptors[i] = (struct wave_descriptor){
            .samples = (int16_t *)(aligned + i * CHUNK_BYTES), .frames = FM_CAPTURE_CHUNK_FRAMES,
            .tag = i + 1,
        };
        __atomic_store_n(&slots[i], i < INITIAL_DESCRIPTORS ? SLOT_QUEUED : SLOT_FREE,
                         __ATOMIC_RELAXED);
        FM_Caches_transfer(FM_capture_descriptors[i].samples, CHUNK_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    }

    const struct sound_open_request request = {
        .format = 3, .input = 3, .wave_callbacks = FM_capture_wave_callbacks, .result = FM_capture_ignore,
    };
    __atomic_store_n(&sent, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&requests, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&acknowledged, 0, __ATOMIC_RELAXED);
    close_posted = 0;
    channel_stopped = 0;
    __atomic_store_n(&owns_engine, 1, __ATOMIC_RELEASE);
    if (!rec_context() || ui_mode_pending ||
        input_record_mode == AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE ||
        movie_drive == AUDIO_CAPTURE_XPP_AUDIO_MOVIE_DRIVE ||
        __atomic_load_n(&beep_dispatching, __ATOMIC_ACQUIRE) ||
        stock_beep_state > 1 || sound_capture_open(&request)) {
        x70_free(allocation);
        allocation = NULL;
        __atomic_store_n(&owns_engine, 0, __ATOMIC_RELEASE);
        return -1;
    }
    for (unsigned i = 0; i < WAIT_ATTEMPTS; ++i) {
        if (sound_capture_state == 3 && wave_capture_state == 2) {
            cursor = 0;
            buffer_index = 0;
            next_index = INITIAL_DESCRIPTORS;
            if (submit(0, INITIAL_DESCRIPTORS))
                break;
            __atomic_store_n(&active, 1, __ATOMIC_RELEASE);
            return 0;
        }
        dispatch_delay_request(1);
    }
    stop_locked();
    free_retired();
    return -1;
}

static unsigned next_locked(int16_t *staging)
{
    if (!active || wave_capture_state != 2)
        return 0;
    /* Drain the completed batch. At 15 UI polls/s, some calls must consume
     * two 50 ms chunks to keep up with the input. */
    const unsigned ready = (wave_capture_complete - cursor) & RING_MASK;
    if (ready > FM_CAPTURE_BUFFER_COUNT) {
        stop_locked();
        return 0;
    }

    unsigned frames = 0;
    for (unsigned i = 0; i < ready; ++i) {
        const unsigned status = __atomic_load_n(&slots[buffer_index], __ATOMIC_ACQUIRE);
        if (status == SLOT_QUEUED)
            break;
        if (status != SLOT_COMPLETE) {
            stop_locked();
            break;
        }
        const int16_t *samples = FM_capture_descriptors[buffer_index].samples;
        FM_Caches_transfer(samples, CHUNK_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        memcpy(staging + 2u * frames, samples, CHUNK_BYTES);
        __atomic_store_n(&slots[buffer_index], SLOT_FREE, __ATOMIC_RELEASE);
        cursor = (cursor + 1u) & RING_MASK;
        buffer_index = (buffer_index + 1u) % FM_CAPTURE_BUFFER_COUNT;
        frames += FM_CAPTURE_CHUNK_FRAMES;
    }
    return frames;
}

int FM_capture_owned_active(void)
{
    return __atomic_load_n(&active, __ATOMIC_ACQUIRE);
}

int FM_capture_owned_start(void)
{
    if (lock_owned(0))
        return -1;
    const int result = start_locked();
    __sync_lock_release(&owned_lock);
    return result;
}

unsigned FM_capture_owned_next(int16_t *staging)
{
    if (lock_owned(0))
        return 0;
    free_retired();
    const unsigned result = next_locked(staging);
    __sync_lock_release(&owned_lock);
    return result;
}

int FM_capture_owned_stop(void)
{
    if (lock_owned(DRAIN_ATTEMPTS))
        return -1;
    const int result = stop_locked();
    free_retired();
    __sync_lock_release(&owned_lock);
    return result;
}

static unsigned engine_owned(void)
{
    return __atomic_load_n(&owns_engine, __ATOMIC_ACQUIRE);
}

int FM_capture_mode_commit(unsigned *args)
{
    (void)args;
    if (engine_owned() && ui_mode_pending &&
        ui_mode_pending != AUDIO_CAPTURE_XPP_AUDIO_UI_REC &&
        ui_mode_pending != AUDIO_CAPTURE_XPP_AUDIO_UI_SETUP_REC)
        FM_capture_owned_stop();
    return 0;
}
/* The boot-time caller of the inner mode commit remains stock. */
FM_HOOK_ENTRY_ARGS(ui_commit_running_frame_mode, FM_capture_mode_commit);

int FM_capture_movie_open(unsigned *args)
{
    if (!engine_owned())
        return 0;
    /* The recorder's handler calls open and then posts its own descriptors. */
    FM_capture_owned_stop();
    (void)args;
    return 0;
}
FM_HOOK_ENTRY_ARGS(recorder_open_movie_sound, FM_capture_movie_open);

int FM_capture_power_off(unsigned *args)
{
    (void)args;
    if (engine_owned())
        FM_capture_owned_stop();
    return 0;
}
FM_HOOK_ENTRY_ARGS_WHEN_BYTE(sys_submit_power_off_request, FM_capture_power_off, owns_engine, 1);

static int rec_context(void)
{
    const unsigned mode = ui_mode;
    return mode == AUDIO_CAPTURE_XPP_AUDIO_UI_REC ||
           (mode == AUDIO_CAPTURE_XPP_AUDIO_UI_SETUP_REC &&
            ui_mode_previous == AUDIO_CAPTURE_XPP_AUDIO_UI_REC);
}

void FM_capture_beep_stock(void);
int FM_capture_beep(unsigned *args)
{
    if (!rec_context() && !engine_owned())
        return 0;
    /* The beep task owns this dispatch. Publish before checking for an
     * owner, and hold the reservation until stock publishes its state. */
    __atomic_store_n(&beep_dispatching, 1, __ATOMIC_RELEASE);
    const int ready = FM_capture_owned_stop() == 0;
    args[0] = ready ? FM_ENTRY_ARGS_STOCK(FM_capture_beep, unsigned (void))() : (unsigned)-10;
    __atomic_store_n(&beep_dispatching, 0, __ATOMIC_RELEASE);
    return 1;
}
FM_HOOK_ENTRY_ARGS(stock_beep_begin, FM_capture_beep);

int FM_capture_menu_close(unsigned *args)
{
    /* 0x20 is the stock menu command, operation 2 closes the menu. */
    if (args[0] == 0x20 && args[1] == 2 && engine_owned())
        FM_capture_owned_stop();
    return 0;
}
FM_ARM32_LONG_ENTRY_ARGS_WHEN_BYTE(ui_exe_record, FM_capture_menu_close, owns_engine, 1);
