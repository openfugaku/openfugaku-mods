#ifndef FM_LIVE_SCHEDULE_H
#define FM_LIVE_SCHEDULE_H

/* Times are unsigned 10 ms monotonic ticks; subtraction permits wrap. */
enum {
    FM_LIVE_RETIRE_FRAMES = 3,
    FM_LIVE_NEUTRAL_FRAMES = 6,
    FM_LIVE_NEUTRAL_TICKS = 15,
    FM_LIVE_GAP_TICKS = 8,
    FM_LIVE_MAX_PLANES = 6,
    FM_LIVE_MAX_RING = 7,
    FM_LIVE_COPY_WINDOW = 16,
    FM_LIVE_REJECT_HOLD = 3,
    FM_LIVE_NO_PLANE = 0xff,
};

enum FM_LiveRestore {
    FM_LIVE_RESTORE_NONE,
    FM_LIVE_RESTORE_WAIT,
    FM_LIVE_RESTORE_PUBLISHED,
};

enum FM_LiveResult {
    FM_LIVE_RESULT_NONE,
    FM_LIVE_RESULT_PUBLISHED,
    FM_LIVE_RESULT_DEFERRED,
    FM_LIVE_RESULT_DROPPED,
};

enum FM_LiveSubmitReason {
    FM_LIVE_SUBMITTED,
    FM_LIVE_SUBMIT_INACTIVE,
    FM_LIVE_SUBMIT_NO_SOURCE,
    FM_LIVE_SUBMIT_THROTTLED,
    FM_LIVE_SUBMIT_NEUTRAL,
    FM_LIVE_SUBMIT_NO_JOB_SLOT,
    FM_LIVE_SUBMIT_NO_PLANE,
};

struct FM_LiveJob {
    unsigned int source, sequence, tick, revision, neutral;
    unsigned char plane, ring_length, copy_ring;
};

struct FM_LiveSchedule {
    unsigned int stock, stock_tick, sequence;
    unsigned int history[FM_LIVE_MAX_RING];
    unsigned int retire[FM_LIVE_MAX_PLANES];
    unsigned int last_submit, neutral, publication_sequence, publication_tick;
    unsigned int occupied;
    unsigned char count, front, retired, have_submit, published, active;
    unsigned char history_count, ring_length, restoring, rejected;
    /* Shortest repeat distance of any staged slot seen in the last
     * FM_LIVE_COPY_WINDOW stagings; survives a ring relearn. */
    unsigned char copy_ring;
    unsigned int copy_sequence;
};

struct FM_LiveStep {
    unsigned int complete, publish_neutral;
    unsigned char front, fresh, restored;
    enum FM_LiveResult result;
    enum FM_LiveSubmitReason submit_reason;
    struct FM_LiveJob job;
};

void FM_LiveSchedule_resetRing(struct FM_LiveSchedule *);
/* The ring has lost a frame. Hold only an already displayed private plane. */
int FM_LiveSchedule_holdRejected(struct FM_LiveSchedule *);
void FM_LiveSchedule_init(struct FM_LiveSchedule *, unsigned int planes);
/* Zero stock marks loss of the qualified output. Zero revision requests native
 * video and keeps observing stock base changes to drain retired planes. While
 * restoring, publication_tick belongs to the confirmed native publication.
 * The offered result is excluded from occupied. job_slot_free describes a
 * different, idle slot. The result can be reclaimed unless it is deferred. */
struct FM_LiveStep FM_LiveSchedule_step(struct FM_LiveSchedule *, unsigned int stock,
    unsigned int tick, unsigned int revision, unsigned int neutral,
    unsigned int published, unsigned int publication_tick,
    const struct FM_LiveJob *result, int worker_idle, enum FM_LiveRestore restore);
/* The ring length a copy may rely on: the measured ring, bounded by the
 * shortest repeat seen recently, or 0 when neither is known. */
unsigned int FM_LiveSchedule_copyRing(const struct FM_LiveSchedule *);
int FM_LiveSchedule_canCopy(const struct FM_LiveJob *, unsigned int sequence, unsigned int tick);
/* Move a queued job onto a newer complete frame of the same ring. Only the
 * source, sequence and tick change, and only when the frame is newer by one
 * to FM_LIVE_MAX_RING frames; the ring must already be measured. */
int FM_LiveSchedule_rebind(struct FM_LiveJob *, const struct FM_LiveJob *latest);
/* A job that starts this long after its frame was staged would lose the source
 * before it ends. The worker drops it when it was already busy: the next stock
 * frame submits a fresh one, which starts with the whole window. slow: the last
 * finished job took longer than about 1.4 frames. Only a ring of four or more
 * slots has the second staging interval that makes a late start possible at all. */
int FM_LiveSchedule_startsLate(const struct FM_LiveJob *, unsigned int tick, int slow);
int FM_LiveSchedule_planesDrained(const struct FM_LiveSchedule *, unsigned int first);
int FM_LiveSchedule_drained(const struct FM_LiveSchedule *);

#endif
