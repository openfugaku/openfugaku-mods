/* XPP readback lifecycle. One serialized writer (the lens adapter); UI readers
 * use read() and never inspect fields directly. A native return code alone is
 * not an accepted reply: the adapter must establish the accepted-store path. */
#ifndef FM_FOCUS_XPP_READBACK_H
#define FM_FOCUS_XPP_READBACK_H
#include <limits.h>

struct FM_FocusReadback {
    unsigned int epoch, serial, valid;
    int position;
    unsigned int pending, exhausted; /* pending is atomic for the press-context reader */
};
struct FM_FocusReadbackTicket { unsigned int epoch, serial; };
struct FM_FocusReadbackSample { unsigned int context, serial; int position; };

/* Motion or a failed/status-invalid read loses the sample without changing
 * calibration identity. Cancel the in-flight request so it cannot restore a
 * position measured before this event. A subsequent begin advances serial. */
static inline void FM_FocusReadback_invalidate(struct FM_FocusReadback *state)
{
    __atomic_store_n(&state->valid, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&state->pending, 0, __ATOMIC_RELEASE);
}

/* A reset includes attachment/calibration invalidation. Never reuse a context
 * after counter exhaustion: a fresh boot is required instead of an ABA wrap. */
static inline void FM_FocusReadback_reset(struct FM_FocusReadback *state)
{
    unsigned int epoch = __atomic_load_n(&state->epoch, __ATOMIC_RELAXED);
    FM_FocusReadback_invalidate(state);
    if (epoch == UINT_MAX) state->exhausted = 1;
    else __atomic_store_n(&state->epoch, epoch + 1, __ATOMIC_RELEASE);
}

/* Refuse overlapping requests. The ticket belongs to this one native request,
 * including its wait; a reset makes an old completion incapable of publishing. */
static inline int FM_FocusReadback_begin(struct FM_FocusReadback *state,
                                       struct FM_FocusReadbackTicket *ticket)
{
    unsigned int epoch = __atomic_load_n(&state->epoch, __ATOMIC_RELAXED);
    unsigned int serial = __atomic_load_n(&state->serial, __ATOMIC_RELAXED);
    if (!epoch || state->exhausted || __atomic_load_n(&state->pending, __ATOMIC_ACQUIRE)) return 0;
    __atomic_store_n(&state->valid, 0, __ATOMIC_RELEASE);
    if (serial == UINT_MAX) { state->exhausted = 1; return 0; }
    __atomic_store_n(&state->serial, serial + 1, __ATOMIC_RELEASE);
    ticket->epoch = epoch;
    ticket->serial = serial + 1;
    __atomic_store_n(&state->pending, 1, __ATOMIC_RELEASE);
    return 1;
}

/* accepted must describe the native accepted-position path, not return == 0.
 * Rejecting this request invalidates its sample. An unrelated/stale completion
 * leaves the current request/sample untouched. No optical bounds are implied. */
static inline int FM_FocusReadback_finish(struct FM_FocusReadback *state,
    const struct FM_FocusReadbackTicket *ticket, int accepted, int position)
{
    if (!__atomic_load_n(&state->pending, __ATOMIC_ACQUIRE) || state->exhausted ||
        ticket->epoch != __atomic_load_n(&state->epoch, __ATOMIC_RELAXED) ||
        ticket->serial != __atomic_load_n(&state->serial, __ATOMIC_RELAXED)) return 0;
    __atomic_store_n(&state->pending, 0, __ATOMIC_RELEASE);
    if (!accepted || position <= -32768 || position > 32767) return 0;
    __atomic_store_n(&state->position, position, __ATOMIC_RELEASE);
    __atomic_store_n(&state->valid, 1, __ATOMIC_RELEASE);
    return 1;
}

/* One bounded snapshot attempt; an interrupted read refuses instead of waiting
 * on another task. Successful samples expose a stable compatibility token and
 * a separate refresh serial. The output remains untouched on refusal. */
static inline int FM_FocusReadback_read(const struct FM_FocusReadback *state,
                                      struct FM_FocusReadbackSample *sample)
{
    struct FM_FocusReadbackSample candidate;
    if (!__atomic_load_n(&state->valid, __ATOMIC_ACQUIRE)) return 0;
    candidate.serial = __atomic_load_n(&state->serial, __ATOMIC_ACQUIRE);
    candidate.context = __atomic_load_n(&state->epoch, __ATOMIC_ACQUIRE);
    candidate.position = __atomic_load_n(&state->position, __ATOMIC_ACQUIRE);
    if (!candidate.context || !candidate.serial ||
        !__atomic_load_n(&state->valid, __ATOMIC_ACQUIRE) ||
        candidate.serial != __atomic_load_n(&state->serial, __ATOMIC_ACQUIRE) ||
        candidate.context != __atomic_load_n(&state->epoch, __ATOMIC_ACQUIRE)) return 0;
    *sample = candidate;
    return 1;
}
#endif
