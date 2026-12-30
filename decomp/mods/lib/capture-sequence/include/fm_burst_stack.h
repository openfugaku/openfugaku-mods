#ifndef FM_BURST_STACK_H
#define FM_BURST_STACK_H

#include <stdbool.h>

/* One press takes a burst of developed frames, aligned with the camera's own
 * estimator, and saves their average as one picture. A body without it links
 * capture-sequence/camera/no-burst-stack: FM_BurstStack_supported is false
 * and the rest refuse. Statuses are 0 or a negative errno. */
#define FM_BURST_STACK_CAPACITY 127
struct FM_BurstStackObservation {
    unsigned int clock_started, first_readout, duration_ticks, readout_count;
    unsigned int final_container, stop_sent, release_ack, producer_done, producer_seen, producer_token;
    int error;
    unsigned int owned_leases, accepted;
    unsigned int readouts[FM_BURST_STACK_CAPACITY + 1];
    /* Lifecycle diagnostics follow the fixed readout window so existing
     * capture readers keep their established offsets. */
    unsigned int start_tick, last_progress_tick, stop_tick, carrier_tick;
    unsigned int saved_sequence, published_count, timeout_stage, completion_token;
    unsigned int pending;
};
extern struct FM_BurstStackObservation FM_BurstStack_observation;

bool FM_BurstStack_supported(void);
/* 0 when the SD card can take the picture. */
int FM_BurstStack_storageStatus(void);
/* Take the working memory before the half-press, and keep the first frame's
 * rendering (white balance, profile) for the whole burst. generation is
 * nonzero and names the burst. */
int FM_BurstStack_reserve(unsigned int generation);
/* Start after the exposure is locked and before the shutter is released.
 * Times use the camera's 10 ms clock. The first readout anchors the
 * provisional window; physical integration offset and rolling tail
 * qualification remain required before calling this exposure timing.
 * send is the caller's own FM_ShootingRequests_send, for letting go of the
 * shutter once the burst has its last frame. */
int FM_BurstStack_start(unsigned int duration_ms, int align, int (*send)(unsigned int event));
/* Every 10 ms on the UI task: 0 while it runs, 1 once saved, or an error. */
int FM_BurstStack_poll(void);
int FM_BurstStack_cancel(int reason);
/* Roll back a burst whose timer never started and whose producer has not
 * emitted an event. This is safe only before the first readout. */
int FM_BurstStack_abortUnstarted(int reason);
int FM_BurstStack_release(void);
unsigned int FM_BurstStack_frames(void);
unsigned int FM_BurstStack_elapsedMs(void);
bool FM_BurstStack_active(void);
bool FM_BurstStack_stopping(void);
bool FM_BurstStack_saving(void);
/* The camera still holds an alignment; nothing can be released. */
bool FM_BurstStack_retained(void);
bool FM_BurstStack_timedOut(void);
/* Stock took the release of the shutter. */
void FM_BurstStack_keysReleased(void);

#endif
