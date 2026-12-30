/* The shared publisher driven by a fake platform part
 * (camera-state-contract.md, "Fake and shared test"). The fake plays stock:
 * its values change first, then it publishes as a platform part does after a
 * hooked store. Subscribers run inline, as on the UI task. */
#include "target/fm_camera_state_provider.h"

#include <assert.h>
#include <stdio.h>

static struct {
    int ready;                      /* stock's data is usable */
    FM_CameraStateValues values;
    unsigned int valid;
    unsigned int samples, seeds;
} stock;

FM_CameraStateCapabilities FM_CameraStateProvider_capabilities(void)
{
    FM_CameraStateCapabilities caps = {0};
    caps.readable = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_PENDING | FM_CAMERA_STATE_SELECTION |
                    FM_CAMERA_STATE_PHASE | FM_CAMERA_STATE_REC_IDLE | FM_CAMERA_STATE_CONTROL |
                    FM_CAMERA_STATE_CAPTURE_INHIBIT | FM_CAMERA_STATE_RAW_TRANSFER | (1u << 20);
    caps.covered = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE | FM_CAMERA_STATE_CAPTURE_ACTIVE;
    caps.guard = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_PHASE | FM_CAMERA_STATE_STILL_CHAIN;
    caps.phases = 1u << FM_CAMERA_STATE_IDLE | 1u << FM_CAMERA_STATE_ACTIVE;
    return caps;
}

unsigned int FM_CameraStateProvider_seed(FM_CameraStateValues *values)
{
    ++stock.seeds;
    if (!stock.ready) return 0;
    *values = stock.values;
    return stock.valid;
}

unsigned int FM_CameraStateProvider_sample(unsigned int required, FM_CameraStateValues *values)
{
    ++stock.samples;
    if (!stock.ready) return 0;
    *values = stock.values;
    return stock.valid & required;
}

void FM_CameraStateProvider_order(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

/* The inline subscriber records what it reads during delivery. */
static struct {
    unsigned int notices;
    FM_CameraStateSnapshot seen;
} ui;

static void on_change(void)
{
    ++ui.notices;
    ui.seen = FM_CameraState_read();
}
FM_ON(FM_CameraStateChanged, on_change);

static FM_CameraStateValues with_mode(enum FM_CameraStateMode mode)
{
    FM_CameraStateValues values = stock.values;
    values.mode = (unsigned char)mode;
    values.recIdle = mode == FM_CAMERA_STATE_REC;
    return values;
}

/* Stock stores a new mode, then the platform part publishes it. */
static void store_mode(enum FM_CameraStateMode mode)
{
    stock.values = with_mode(mode);
    FM_CameraState_publish(&stock.values, stock.valid);
}

static void activate(enum FM_CameraStateMode mode)
{
    FM_CameraState_drain();
    stock.ready = 1;
    stock.valid = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE;
    stock.values = with_mode(mode);
    ui.notices = 0;
}

static void check_mode(FM_CameraStateSnapshot snap, enum FM_CameraStateMode mode, unsigned int revision)
{
    assert(snap.valid & FM_CAMERA_STATE_MODE);
    assert(snap.values.mode == mode);
    assert(snap.values.recIdle == (mode == FM_CAMERA_STATE_REC));
    assert(snap.revision == revision);
}

/* 1. Reads before readiness, seeding in REC and PLAYBACK, a runtime install
 *    with stock already active, and a drain followed by a fresh activation. */
static void startup_and_drain(void)
{
    FM_CameraStateSnapshot snap;
    FM_CameraState_drain();
    stock.ready = 0;
    ui.notices = 0;
    snap = FM_CameraState_read();
    assert(snap.valid == 0 && snap.revision == 0);

    activate(FM_CAMERA_STATE_REC);
    check_mode(FM_CameraState_read(), FM_CAMERA_STATE_REC, 0);
    FM_CameraState_seed(&stock.values, stock.valid);
    check_mode(FM_CameraState_read(), FM_CAMERA_STATE_REC, 0);
    assert(ui.notices == 0);

    activate(FM_CAMERA_STATE_PLAYBACK);
    FM_CameraState_seed(&stock.values, stock.valid);
    check_mode(FM_CameraState_read(), FM_CAMERA_STATE_PLAYBACK, 0);
    assert(ui.notices == 0);

    /* Runtime install while stock is in REC: the platform part seeds from
     * the value before its first hooked store, which repeats it. */
    activate(FM_CAMERA_STATE_REC);
    FM_CameraState_seed(&stock.values, stock.valid);
    store_mode(FM_CAMERA_STATE_REC);
    assert(ui.notices == 0);
    check_mode(FM_CameraState_read(), FM_CAMERA_STATE_REC, 0);

    /* A second seed in the same activation changes nothing. */
    {
        FM_CameraStateValues other = with_mode(FM_CAMERA_STATE_OTHER);
        FM_CameraState_seed(&other, stock.valid);
        check_mode(FM_CameraState_read(), FM_CAMERA_STATE_REC, 0);
    }

    store_mode(FM_CAMERA_STATE_PLAYBACK);
    assert(ui.notices == 1);
    FM_CameraState_drain();
    snap = FM_CameraState_read();
    check_mode(snap, FM_CAMERA_STATE_PLAYBACK, 0);  /* live seed, no baseline */
    assert(ui.notices == 1);
}

/* 2. Every mode, inline revision and validity, duplicates, a missed
 *    REC-PLAYBACK-REC round trip, a pending destination before its commit,
 *    and movie selection apart from recording. */
static void modes(void)
{
    static const enum FM_CameraStateMode walk[] = {
        FM_CAMERA_STATE_PLAYBACK, FM_CAMERA_STATE_SETUP_FROM_PLAYBACK, FM_CAMERA_STATE_PLAYBACK,
        FM_CAMERA_STATE_REC, FM_CAMERA_STATE_SETUP_FROM_REC, FM_CAMERA_STATE_REC,
        FM_CAMERA_STATE_OTHER, FM_CAMERA_STATE_REC,
    };
    unsigned int i, revision;
    FM_CameraStateSnapshot before;

    activate(FM_CAMERA_STATE_REC);
    FM_CameraState_seed(&stock.values, stock.valid);
    for (i = 0; i < sizeof walk / sizeof walk[0]; ++i) {
        store_mode(walk[i]);
        assert(ui.notices == i + 1);
        check_mode(ui.seen, walk[i], i + 1);   /* published before delivery */
        store_mode(walk[i]);                  /* duplicate */
        assert(ui.notices == i + 1);
    }
    revision = FM_CameraState_read().revision;

    /* A caller that missed both notices still sees a new revision. */
    before = FM_CameraState_read();
    store_mode(FM_CAMERA_STATE_PLAYBACK);
    store_mode(FM_CAMERA_STATE_REC);
    check_mode(FM_CameraState_read(), before.values.mode, revision + 2);
    assert(FM_CameraState_read().revision != before.revision);

    /* The pending destination is published before the commit. */
    stock.valid |= FM_CAMERA_STATE_PENDING;
    stock.values.pending = FM_CAMERA_STATE_PENDING_KNOWN;
    stock.values.pendingMode = FM_CAMERA_STATE_PLAYBACK;
    FM_CameraState_publish(&stock.values, stock.valid);
    assert(ui.seen.values.mode == FM_CAMERA_STATE_REC);
    assert(ui.seen.values.pending == FM_CAMERA_STATE_PENDING_KNOWN);
    assert(ui.seen.values.pendingMode == FM_CAMERA_STATE_PLAYBACK);
    stock.values.pending = FM_CAMERA_STATE_PENDING_NONE;
    stock.values.pendingMode = FM_CAMERA_STATE_REC;   /* stale; not compared */
    store_mode(FM_CAMERA_STATE_PLAYBACK);
    assert(ui.seen.values.pending == FM_CAMERA_STATE_PENDING_NONE && ui.seen.values.pendingMode == 0);
    store_mode(FM_CAMERA_STATE_REC);

    /* Movie standby selects the movie program without recording. */
    stock.valid |= FM_CAMERA_STATE_SELECTION;
    stock.values.selection = FM_CAMERA_STATE_MOVIE;
    revision = ui.notices;
    FM_CameraState_publish(&stock.values, stock.valid);
    assert(ui.notices == revision + 1);
    assert(ui.seen.values.mode == FM_CAMERA_STATE_REC && ui.seen.values.selection == FM_CAMERA_STATE_MOVIE);
    store_mode(FM_CAMERA_STATE_MOVIE_RECORDING);
    assert(ui.seen.values.selection == FM_CAMERA_STATE_MOVIE);
    assert(ui.seen.values.recIdle == 0);
    store_mode(FM_CAMERA_STATE_REC);
    assert(ui.seen.values.selection == FM_CAMERA_STATE_MOVIE);

    /* A field becoming valid is a change; values of invalid fields are not. */
    revision = ui.notices;
    stock.values.controllerIdle = 1;
    FM_CameraState_publish(&stock.values, stock.valid);
    assert(ui.notices == revision);
    stock.valid |= FM_CAMERA_STATE_CONTROLLER_IDLE;
    FM_CameraState_publish(&stock.values, stock.valid);
    assert(ui.notices == revision + 1 && (ui.seen.valid & FM_CAMERA_STATE_CONTROLLER_IDLE));
    stock.valid &= ~FM_CAMERA_STATE_CONTROLLER_IDLE;
    FM_CameraState_publish(&stock.values, stock.valid);
    assert(ui.notices == revision + 2 && !(ui.seen.valid & FM_CAMERA_STATE_CONTROLLER_IDLE));
    assert(ui.seen.values.controllerIdle == 0);
}

/* 3. Shot phases: the display priority of overlapping signals, ACTIVE as
 *    coarse activity, and REC with readiness unknown. */
static void phases(void)
{
    FM_CameraStateSnapshot snap;
    assert(FM_CameraState_phase(0) == FM_CAMERA_STATE_IDLE);
    assert(FM_CameraState_phase(FM_CAMERA_STATE_SIGNAL_ACTIVE) == FM_CAMERA_STATE_ACTIVE);
    assert(FM_CameraState_phase(FM_CAMERA_STATE_SIGNAL_SETTLING | FM_CAMERA_STATE_SIGNAL_ACTIVE) ==
           FM_CAMERA_STATE_SETTLING);
    assert(FM_CameraState_phase(FM_CAMERA_STATE_SIGNAL_HALF_PRESS | FM_CAMERA_STATE_SIGNAL_SETTLING) ==
           FM_CAMERA_STATE_HALF_PRESS);
    assert(FM_CameraState_phase(FM_CAMERA_STATE_SIGNAL_SAVING | FM_CAMERA_STATE_SIGNAL_HALF_PRESS) ==
           FM_CAMERA_STATE_SAVING);
    assert(FM_CameraState_phase(FM_CAMERA_STATE_SIGNAL_EXPOSING | FM_CAMERA_STATE_SIGNAL_SAVING |
                                FM_CAMERA_STATE_SIGNAL_HALF_PRESS | FM_CAMERA_STATE_SIGNAL_SETTLING) ==
           FM_CAMERA_STATE_EXPOSING);

    /* A second-stage control value with an inhibit or a RAW transfer opening
     * and closing stays a control value; the phase follows the signals. */
    activate(FM_CAMERA_STATE_REC);
    stock.valid = FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_PHASE | FM_CAMERA_STATE_CONTROL |
                  FM_CAMERA_STATE_CAPTURE_INHIBIT | FM_CAMERA_STATE_RAW_TRANSFER;
    FM_CameraState_seed(&stock.values, stock.valid);
    stock.values.control = FM_CAMERA_STATE_CONTROL_SECOND_STAGE;
    stock.values.phase = FM_CameraState_phase(FM_CAMERA_STATE_SIGNAL_HALF_PRESS);
    FM_CameraState_publish(&stock.values, stock.valid);
    stock.values.captureInhibit = 1;
    FM_CameraState_publish(&stock.values, stock.valid);
    stock.values.rawTransfer = 1;
    FM_CameraState_publish(&stock.values, stock.valid);
    stock.values.captureInhibit = stock.values.rawTransfer = 0;
    FM_CameraState_publish(&stock.values, stock.valid);
    snap = FM_CameraState_read();
    assert(snap.values.phase == FM_CAMERA_STATE_HALF_PRESS);
    assert(snap.values.control == FM_CAMERA_STATE_CONTROL_SECOND_STAGE);

    /* REC whose readiness the provider cannot tell: REC_IDLE is not valid,
     * which is not the same as false. */
    assert(snap.values.mode == FM_CAMERA_STATE_REC && !(snap.valid & FM_CAMERA_STATE_REC_IDLE));
}

/* 4. A commit seen without values: the hint rereads stock and notifies even
 *    when the reread is unchanged; a transition-only change stays visible to
 *    the live sample without any event. */
static void hints(void)
{
    unsigned int notices;
    FM_CameraStateSample sample;
    activate(FM_CAMERA_STATE_REC);
    FM_CameraState_seed(&stock.values, stock.valid);
    notices = ui.notices;
    FM_CameraState_publishHint();
    assert(ui.notices == notices + 1);
    check_mode(ui.seen, FM_CAMERA_STATE_REC, 1);

    stock.values = with_mode(FM_CAMERA_STATE_PLAYBACK);   /* no hooked store */
    sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE);
    assert(sample.valid == FM_CAMERA_STATE_MODE && sample.values.mode == FM_CAMERA_STATE_PLAYBACK);
    assert(ui.notices == notices + 1);
    check_mode(FM_CameraState_read(), FM_CAMERA_STATE_REC, 1);
    FM_CameraState_publishHint();
    check_mode(ui.seen, FM_CAMERA_STATE_PLAYBACK, 2);
}

/* 4a. A store before stock's data is usable publishes nothing valid; it
 *     sets no baseline, so the first read after the UI initializes sees it. */
static void early_store(void)
{
    FM_CameraStateValues none = {0};
    unsigned int notices;
    activate(FM_CAMERA_STATE_REC);
    notices = ui.notices;
    stock.ready = 0;
    FM_CameraState_publish(&none, 0);
    assert(ui.notices == notices);
    stock.ready = 1;
    check_mode(FM_CameraState_read(), FM_CAMERA_STATE_REC, 0);
}

/* 4b. REC idle is read live: a transition that ends without a hooked store
 *     leaves the snapshot busy, and FM_CameraState_recIdle still sees idle. */
static void rec_idle(void)
{
    activate(FM_CAMERA_STATE_REC);
    stock.values.recIdle = 0;                           /* entering REC: busy */
    FM_CameraState_seed(&stock.values, stock.valid);
    assert(!FM_CameraState_recIdle());
    stock.values.recIdle = 1;                           /* no hooked store */
    assert(FM_CameraState_read().values.recIdle == 0);
    assert(FM_CameraState_recIdle());
    stock.ready = 0;
    assert(!FM_CameraState_recIdle());                  /* unknown is not idle */
    stock.ready = 1;
}

/* 5. The guard sample at native issue: it changes no revision, notice or
 *    seed count, overlaps a publication safely, and reports a required field
 *    it cannot establish as invalid so the guard defers. */
static void guard(void)
{
    FM_CameraStateSample sample;
    FM_CameraStateSnapshot before;
    unsigned int notices, seeds;
    activate(FM_CAMERA_STATE_REC);
    stock.valid |= FM_CAMERA_STATE_PHASE;
    stock.values.phase = FM_CAMERA_STATE_IDLE;
    FM_CameraState_seed(&stock.values, stock.valid);
    before = FM_CameraState_read();
    notices = ui.notices;
    seeds = stock.seeds;

    stock.values.phase = FM_CAMERA_STATE_EXPOSING;      /* a last-moment shot */
    sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_PHASE | FM_CAMERA_STATE_STILL_CHAIN);
    assert(sample.values.phase == FM_CAMERA_STATE_EXPOSING);
    assert((sample.valid & FM_CAMERA_STATE_STILL_CHAIN) == 0);   /* defer */
    assert(sample.values.stillChain == 0);
    assert(FM_CameraState_read().revision == before.revision);
    assert(ui.notices == notices && stock.seeds == seeds);

    stock.ready = 0;
    sample = FM_CameraState_sample(FM_CAMERA_STATE_MODE);
    assert(sample.valid == 0);
    stock.ready = 1;
    FM_CameraState_publish(&stock.values, stock.valid);
    sample = FM_CameraState_sample(FM_CAMERA_STATE_PHASE);
    assert(sample.valid == FM_CAMERA_STATE_PHASE && sample.values.phase == FM_CAMERA_STATE_EXPOSING);
    assert(FM_CameraState_read().revision == before.revision + 1);
}

static void capabilities(void)
{
    FM_CameraStateCapabilities caps = FM_CameraState_capabilities();
    assert(caps.readable == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_PENDING | FM_CAMERA_STATE_SELECTION |
                             FM_CAMERA_STATE_PHASE | FM_CAMERA_STATE_REC_IDLE | FM_CAMERA_STATE_CONTROL |
                             FM_CAMERA_STATE_CAPTURE_INHIBIT | FM_CAMERA_STATE_RAW_TRANSFER));
    /* Coverage and guard fields are only ever readable ones. */
    assert(caps.covered == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_REC_IDLE));
    assert(caps.guard == (FM_CAMERA_STATE_MODE | FM_CAMERA_STATE_PHASE));
    assert(caps.remoteHalfPress == 0);
}

int main(void)
{
    startup_and_drain();
    modes();
    phases();
    hints();
    early_store();
    rec_idle();
    guard();
    capabilities();
    puts("camera-state contract: ok");
    return 0;
}
