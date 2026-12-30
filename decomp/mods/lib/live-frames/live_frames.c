/* The order of requests that gets live frames out of a camera, written once.
 * A provider makes each request (fm_live_frames_provider.h); this file decides which comes
 * next. One request is open at a time, and what the client wants is looked at
 * only in the four resting states: nothing running, waiting for a frame,
 * a frame lent to the client, and refused.
 *
 * REFUSED: the camera did not give the control away, or did not take the size,
 * because it is busy. It says so for a moment after it was left alone for a
 * while, but also while it takes a photo. Which it is, only the camera knows:
 * the provider says when it is worth asking (within a time of its own), and then
 * the whole start is asked for again, from the size on. ASKS bounds how often. The
 * camera is never told to start without having given the control away, so live
 * view does not begin in the middle of a photo. */
#include "fm_live_frames.h"
#include "fm_live_frames_provider.h"

enum state {
    IDLE,           /* rest: live view is off */
    SIZE,           /* request: choose the size */
    STARTING,       /* request: start live view */
    TAKING,         /* request: host control, after a refused start */
    WAITING,        /* rest: live view runs, no frame yet */
    FETCHING,       /* request: the announced frame's memory */
    LENT,           /* rest: the client holds the frame */
    DISCARDING,     /* request: give the frame back */
    STOPPING,       /* request: stop live view */
    RETURNING,      /* request: control back to the camera */
    REFUSED,        /* rest: the camera is busy, the start is asked for again when it is ready */
};

enum { ASKS = 4 };  /* how often one start is asked for again */

static struct {
    uint8_t state;
    uint8_t want;       /* the client wants frames */
    uint8_t restart;    /* the client started again: stop first, then start at the new size */
    uint8_t retried;    /* this start was already tried again with host control */
    uint8_t early;      /* a frame was announced before the start was answered */
    uint8_t asks;       /* how often this start may still be asked for again */
    uint32_t width, height;
    FM_LiveFramesFrame frame;
} live;

static void step(void);

/* The whole start, from the size on. */
static void ask(void)
{
    live.retried = 0;
    live.state = SIZE;
    if (!FM_LiveFramesProvider_size(live.width, live.height)) {
        live.state = IDLE;
        live.want = 0;
    }
}

static int wanted(void)
{
    return live.want && !live.restart;
}

/* A start's request was refused, so the camera gave nothing. Rest until it is
 * ready to be asked again; when the client stopped or started again while the
 * request was open, follow that at once instead. 0: it was asked often enough,
 * or nobody can say when it is ready. */
static int ask_later(void)
{
    if (!wanted()) {
        live.state = REFUSED;
        step();
        return 1;
    }
    if (!live.asks)
        return 0;
    live.asks--;
    live.state = REFUSED;           /* before the provider looks for it */
    return FM_LiveFramesProvider_awaitReady();
}

static void start(void)
{
    live.early = 0;
    live.state = STARTING;
    FM_LiveFramesProvider_start();
}

static void fetch(void)
{
    live.state = FETCHING;
    FM_LiveFramesProvider_fetch();
}

static void discard(void)
{
    live.state = DISCARDING;
    FM_LiveFramesProvider_discard();
}

/* Control goes back to the camera after every stop and after a start that
 * failed: the host has it only while frames run. */
static void give_back(void)
{
    live.state = RETURNING;
    FM_LiveFramesProvider_control(0);
}

/* Move toward what the client wants. Acts in the resting states only. */
static void step(void)
{
    switch (live.state) {
    case REFUSED:
        if (wanted())
            return;
        live.state = IDLE;          /* nothing was taken, so nothing is given back */
        /* fall through */
    case IDLE:
        live.restart = 0;
        if (!live.want)
            return;
        live.asks = ASKS;
        ask();
        return;
    case WAITING:
        if (wanted())
            return;
        live.state = STOPPING;
        FM_LiveFramesProvider_stop();
        return;
    case LENT:
        if (!wanted())
            discard();
        return;
    default:
        return;
    }
}

void FM_LiveFrames_start(uint32_t width, uint32_t height, FM_LiveFramesFrame frame)
{
    live.width = width;
    live.height = height;
    live.frame = frame;
    live.want = 1;
    live.restart = 1;
    step();
}

void FM_LiveFrames_stop(void)
{
    live.want = 0;
    step();
}

void FM_LiveFrames_release(void)
{
    if (live.state == LENT)
        discard();
}

void FM_LiveFrames_reset(void)
{
    live.state = IDLE;
    live.want = 0;
    live.restart = 0;
    live.early = 0;
}

int FM_LiveFrames_idle(void)
{
    return live.state == IDLE && !live.want;
}

int FM_LiveFrames_providerExpecting(void)
{
    return live.state == WAITING || live.state == STARTING;
}

int FM_LiveFrames_providerRefused(void)
{
    return live.state == REFUSED;
}

void FM_LiveFrames_providerReady(int ready)
{
    if (live.state != REFUSED)
        return;                 /* the client stopped, or the cable is out */
    if (ready) {
        ask();
        return;
    }
    live.want = 0;
    step();
}

void FM_LiveFrames_providerAnnounced(void)
{
    if (live.state == STARTING)
        live.early = 1;         /* fetched once the start is answered */
    else if (live.state == WAITING)
        fetch();
}

void FM_LiveFrames_providerDone(uint32_t result)
{
    switch (live.state) {
    case SIZE:
        /* A size that stays refused leaves the camera's own; the frames still flow. */
        if (!result || !ask_later())
            start();
        return;
    case TAKING:
        if (!result) {
            start();
        } else if (!ask_later()) {
            live.want = 0;
            live.state = IDLE;
        }
        return;
    case STARTING:
        if (result && !live.retried) {
            /* Refused while the camera has control: take it and try once more. */
            live.retried = 1;
            live.state = TAKING;
            FM_LiveFramesProvider_control(1);
            return;
        }
        if (result) {
            if (wanted())           /* a new start stands, and follows once control is back */
                live.want = 0;
            give_back();
            return;
        }
        live.state = WAITING;
        if (live.early && wanted()) {
            live.early = 0;
            fetch();
            return;
        }
        step();
        return;
    case DISCARDING:
        live.state = WAITING;
        step();
        return;
    case STOPPING:
        give_back();
        return;
    case RETURNING:
        live.state = IDLE;
        step();
        return;
    default:
        return;                 /* an answer nothing is waiting for */
    }
}

void FM_LiveFrames_providerFrame(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count, int ok)
{
    if (live.state != FETCHING)
        return;
    if (!ok || !count || !wanted()) {
        discard();
        return;
    }
    live.state = LENT;
    live.frame(chunk, bytes, count);
}
