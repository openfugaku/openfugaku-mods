#include "fm_live_schedule.h"

void FM_LiveSchedule_init(struct FM_LiveSchedule *s, unsigned int planes)
{
    s->stock = s->stock_tick = s->sequence = 0;
    s->occupied = 0;
    s->last_submit = s->neutral = s->publication_sequence = s->publication_tick = 0;
    s->count = planes == 3 || planes == 5 || planes == FM_LIVE_MAX_PLANES ? planes : 0;
    s->front = FM_LIVE_NO_PLANE;
    s->retired = s->have_submit = s->published = s->active = s->restoring = 0;
    s->rejected = 0;
    FM_LiveSchedule_resetRing(s);
}

static void retire_front(struct FM_LiveSchedule *s)
{
    if (s->front == FM_LIVE_NO_PLANE) return;
    s->retire[s->front] = s->sequence;
    s->retired |= 1u << s->front;
    s->front = FM_LIVE_NO_PLANE;
}

static unsigned int writable(const struct FM_LiveSchedule *s, unsigned int occupied)
{
    for (unsigned int p = 0; p < s->count; ++p) {
        if (!(occupied & (1u << p)) && p != s->front && (!(s->retired & (1u << p)) ||
            s->sequence - s->retire[p] >= FM_LIVE_RETIRE_FRAMES))
            return p;
    }
    return FM_LIVE_NO_PLANE;
}

void FM_LiveSchedule_resetRing(struct FM_LiveSchedule *s)
{
    s->history_count = s->ring_length = s->copy_ring = 0;
    s->copy_sequence = 0;
}

int FM_LiveSchedule_holdRejected(struct FM_LiveSchedule *s)
{
    s->stock = 0;
    FM_LiveSchedule_resetRing(s);
    if (s->rejected > FM_LIVE_REJECT_HOLD) return 0;
    ++s->rejected;
    return s->rejected <= FM_LIVE_REJECT_HOLD && s->front != FM_LIVE_NO_PLANE;
}

static void record_base(struct FM_LiveSchedule *s, unsigned int base)
{
    unsigned int count = s->history_count;
    unsigned int distance = 0;
    for (unsigned int i = 0; i < count; ++i) {
        if (s->history[i] == base) {
            distance = i + 1;
            break;
        }
    }
    if (distance && (!s->copy_ring || distance <= s->copy_ring ||
                     s->sequence - s->copy_sequence > FM_LIVE_COPY_WINDOW)) {
        s->copy_ring = distance;
        s->copy_sequence = s->sequence;
    }
    if (s->ring_length && distance != s->ring_length) {
        /* Start learning at the first new staging order. */
        s->ring_length = 0;
        count = 0;
    } else if (distance) {
        s->ring_length = distance;
    }
    if (count < FM_LIVE_MAX_RING) ++count;
    for (unsigned int i = count - 1; i > 0; --i) s->history[i] = s->history[i - 1];
    s->history[0] = base;
    s->history_count = count;
}

static int publication_settled(const struct FM_LiveSchedule *s, unsigned int tick)
{
    return s->published && s->sequence - s->publication_sequence >= FM_LIVE_NEUTRAL_FRAMES &&
           tick - s->publication_tick > FM_LIVE_NEUTRAL_TICKS;
}

static void record_publication(struct FM_LiveSchedule *s, unsigned int tick)
{
    s->published = 1;
    s->publication_sequence = s->sequence;
    s->publication_tick = tick;
}

unsigned int FM_LiveSchedule_copyRing(const struct FM_LiveSchedule *s)
{
    unsigned int ring = s->ring_length;
    unsigned int recent = s->copy_ring &&
        s->sequence - s->copy_sequence <= FM_LIVE_COPY_WINDOW ? s->copy_ring : 0u;
    if (!ring || (recent && recent < ring)) ring = recent;
    return ring;
}

int FM_LiveSchedule_canCopy(const struct FM_LiveJob *job, unsigned int sequence, unsigned int tick)
{
    unsigned int age = sequence - job->sequence;
    /* With four or more slots between repeats, one extra staging interval
     * leaves a full interval before stock can begin rewriting this source.
     * copy_ring is the shortest recent repeat, so a ring that is being
     * relearned (AF grows the ring by one slot) keeps its margin. */
    return age <= (job->copy_ring >= 4 ? 1u : 0u) &&
           (job->copy_ring >= 3 || job->tick == tick);
}

/* A queued job starts on a frame that is already one or more frames old: the
 * job was bound when it was submitted and waited behind the running job.
 * Bind it to the newest complete frame instead when that frame belongs to the
 * same ring and is newer, so the job reads a full staging interval. The
 * caller passes the frame it would submit now; its revision, neutral and
 * plane are not the job's. */
int FM_LiveSchedule_rebind(struct FM_LiveJob *job, const struct FM_LiveJob *latest)
{
    unsigned int age;
    if (latest->ring_length != job->ring_length || !job->ring_length) return 0;
    age = latest->sequence - job->sequence;
    if (!age || age > FM_LIVE_MAX_RING) return 0;
    job->source = latest->source;
    job->sequence = latest->sequence;
    job->tick = latest->tick;
    return 1;
}

struct FM_LiveStep FM_LiveSchedule_step(struct FM_LiveSchedule *s, unsigned int stock,
    unsigned int tick, unsigned int revision, unsigned int neutral,
    unsigned int published, unsigned int publication_tick,
    const struct FM_LiveJob *result, int job_slot_free, enum FM_LiveRestore restore)
{
    struct FM_LiveStep step = {
        .front = FM_LIVE_NO_PLANE,
        .submit_reason = FM_LIVE_SUBMIT_INACTIVE,
        .job = {.plane = FM_LIVE_NO_PLANE},
    };
    if (!stock) {
        retire_front(s);
        s->stock = 0;
        FM_LiveSchedule_resetRing(s);
        s->neutral = s->published = s->have_submit = s->active = s->restoring = 0;
        return step;
    }

    s->rejected = 0;
    int changed = s->stock && stock != s->stock;
    if (tick - s->stock_tick > FM_LIVE_GAP_TICKS) FM_LiveSchedule_resetRing(s);
    if (changed) {
        ++s->sequence;
        if (tick - s->stock_tick <= FM_LIVE_GAP_TICKS)
            step.complete = s->stock;
    }
    if (stock != s->stock) {
        record_base(s, stock);
        s->stock_tick = tick;
    }
    s->stock = stock;
    if (changed && result) step.result = FM_LIVE_RESULT_DROPPED;
    if (!revision || restore) {
        s->have_submit = s->active = 0;
        if (!s->restoring || restore != FM_LIVE_RESTORE_PUBLISHED) s->published = 0;
        s->restoring = restore != FM_LIVE_RESTORE_NONE;
        s->neutral = 0;
        if (restore == FM_LIVE_RESTORE_PUBLISHED && !s->published)
            record_publication(s, publication_tick);
        if (!restore || publication_settled(s, tick)) {
            retire_front(s);
            step.restored = 1;
        }
        step.front = s->front;
        return step;
    }
    s->restoring = 0;
    if (!s->active) step.complete = 0;
    s->active = 1;
    if (neutral != s->neutral) {
        s->neutral = neutral;
        s->published = 0;
    }
    if (neutral && !s->published && neutral == published)
        record_publication(s, publication_tick);

    int holding = neutral && !publication_settled(s, tick);
    unsigned int occupied = s->occupied;
    unsigned int age = result ? s->sequence - result->sequence : 0;
    int extra_interval = result && result->revision && result->ring_length >= 4 &&
                         result->ring_length == s->ring_length;
    if (changed && result && step.complete && age && age <= 1u + extra_interval &&
        result->neutral == neutral &&
        (result->revision == revision || (!result->revision && s->front == FM_LIVE_NO_PLANE))) {
        /* Six planes fit one front, three retirees and two jobs. Keep
         * one extra interval of latency when the next job can still start. */
        unsigned int with_result = occupied | (1u << result->plane);
        if (age == 1 && extra_interval && !holding && s->count == FM_LIVE_MAX_PLANES &&
            job_slot_free && writable(s, with_result) != FM_LIVE_NO_PLANE) {
            step.result = FM_LIVE_RESULT_DEFERRED;
            occupied = with_result;
        } else {
            retire_front(s);
            s->front = result->plane;
            s->retired &= ~(1u << s->front);
            step.result = FM_LIVE_RESULT_PUBLISHED;
            step.fresh = 1;
        }
    }
    step.front = s->front;
    if (neutral && neutral != published && s->front != FM_LIVE_NO_PLANE)
        step.publish_neutral = neutral;

    if (!step.complete) {
        step.submit_reason = FM_LIVE_SUBMIT_NO_SOURCE;
        return step;
    }
    if (s->count == 3 && s->have_submit && s->sequence - s->last_submit < 2) {
        step.submit_reason = FM_LIVE_SUBMIT_THROTTLED;
        return step;
    }
    /* Warm-up holds raw stock only before the request can change hardware. */
    if (holding && (s->front != FM_LIVE_NO_PLANE || neutral == published)) {
        step.submit_reason = FM_LIVE_SUBMIT_NEUTRAL;
        return step;
    }
    if (!job_slot_free && (step.result == FM_LIVE_RESULT_NONE ||
                           step.result == FM_LIVE_RESULT_DEFERRED)) {
        step.submit_reason = FM_LIVE_SUBMIT_NO_JOB_SLOT;
        return step;
    }

    unsigned int plane = writable(s, occupied);
    step.submit_reason = FM_LIVE_SUBMIT_NO_PLANE;
    if (plane != FM_LIVE_NO_PLANE) {
        step.job = (struct FM_LiveJob){
            step.complete, s->sequence, tick, holding ? 0u : revision, neutral, plane, s->ring_length,
            (unsigned char)FM_LiveSchedule_copyRing(s)
        };
        s->last_submit = s->sequence;
        s->have_submit = 1;
        step.submit_reason = FM_LIVE_SUBMITTED;
    }
    return step;
}

int FM_LiveSchedule_startsLate(const struct FM_LiveJob *job, unsigned int tick, int slow)
{
    return job->copy_ring >= 4 && tick - job->tick >= (slow ? 1u : 2u);
}

int FM_LiveSchedule_planesDrained(const struct FM_LiveSchedule *s, unsigned int first)
{
    if (s->front < FM_LIVE_MAX_PLANES && s->front >= first) return 0;
    for (unsigned int p = first; p < FM_LIVE_MAX_PLANES; ++p)
        if ((s->retired & (1u << p)) &&
            s->sequence - s->retire[p] < FM_LIVE_RETIRE_FRAMES) return 0;
    return 1;
}

int FM_LiveSchedule_drained(const struct FM_LiveSchedule *s)
{
    return FM_LiveSchedule_planesDrained(s, 0);
}
