/* MF Snap Focus action. The bindings library owns physical button lifetimes
 * and lib/focus the lens; when to move, instant AF, double tap and what the
 * mark shows stay here. */
#include "fm_event.h"
#include "fm_features.h"
#include "fm_focus_preset_mark.h"
#include "fm_lifetime_timer.h"
#include "snap_focus.h"
#include "x70_menu.h"

/* ---------------------------------------------------------- options
 * Defaults = DEFAULTS of tools/x70_snap_focus_patch.py; set by name through
 * the manifest symbols. The mark's places (snap_badge_x, ...) are lib/focus's. */
unsigned int snap_enabled = 1;
int snap_overlay_ms = 1500;      /* 0: no overlay */
int snap_overlay_column = 13;    /* 1..32, 20 px units */
int snap_overlay_row = 1;        /* 1..10, 48 px units */
char snap_label[16] = "Snap 1m"; /* used when snap_use_distance_table == 0 */
int snap_settle_ms = 400;        /* wait before the return move */
unsigned int snap_use_distance_table = 1; /* text from the nearest table label (patch: table count != 0) */
unsigned int snap_graphics = 1;

/* ---------------------------------------------------------- state and logs */
struct snap_runtime snap_runtime;
struct snap_log snap_log;
unsigned int snap_refusal_stage;
char snap_distance_label[8] = "1m";  /* label of the table entry nearest snap_target */
/* Compiler-produced offsets stay in unloaded metadata, outside camera RAM. */
#define SNAP_RUNTIME_OFFSET(field) \
    const unsigned int snap_runtime_##field##_offset \
    FM_WALKTHROUGH_LAYOUT = \
        __builtin_offsetof(struct snap_runtime, field)
SNAP_RUNTIME_OFFSET(ov_started);
SNAP_RUNTIME_OFFSET(ov_fired);
SNAP_RUNTIME_OFFSET(gfx_kind);
#undef SNAP_RUNTIME_OFFSET
static char blocked_text[] = "Snap blocked";
static char blank_text[] = "            ";

static struct x70_timer overlay_timer, double_tap_timer, return_timer;
static struct x70_timer double_tap_retry_timer;
static void snap_double_tap_retry_timer(void);

static int start_oneshot(unsigned int ms, void (*callback)(void), struct x70_timer *timer,
                         unsigned int *handle)
{
    int status = x70_timer_start(timer, X70_TIMER_ONESHOT, ms, callback);
    *handle = timer->handle;
    return status;
}

/* ---------------------------------------------------------- text */

/* runtime.text = prefix + label nearest the target, and the distance label
 * (patch .Lcompose). The patch also stored the triangle x and the badge
 * width of the entry; the mark derives both from the target when it draws. */
static void compose(void)
{
    volatile char *out = snap_runtime.text;
    const char *in, *label;
    char buffer[8];
    unsigned int i;
    int target;

    if (!READ(snap_use_distance_table) || !FM_FocusPreset_hasTargetText()) {
        for (i = 0; i < 15; i++)
            out[i] = snap_label[i];
        out[15] = 0;
        return;
    }
    if (!snap_current_target(&target) || !(label = snap_target_text(target, buffer))) {
        out[0] = 0;
        snap_distance_label[0] = 0;
        BARRIER();
        return;
    }
    in = READ(snap_runtime.set_mode) ? "Set " : "Snap ";
    while (*in)
        *out++ = *in++;
    for (i = 0; i < 7 && label[i]; i++)
        *out++ = label[i];
    *out = 0;
    for (i = 0; i < 7 && label[i]; i++)
        snap_distance_label[i] = label[i];
    snap_distance_label[i] = 0;
    BARRIER();
}

/* settings.c after loading the file. */
void snap_recompose(void)
{
    compose();
}

void snap_overlay_timer(void);

/* Show text or the fired/blocked badge and start the clear timer (patch
 * .Lshow). */
static void show(char *text)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation, ms = READ(snap_overlay_ms);
    int column, row;

    if (ms == 0)
        return;
    if (READ(snap_graphics)) {              /* graphics: filled or red badge */
        rt->gfx_kind = text == blocked_text ? FM_FocusPresetMark_BLOCKED : FM_FocusPresetMark_FIRED;
    } else {
        column = READ(snap_overlay_column);
        row = READ(snap_overlay_row);
        rt->ov_shown_column = column;
        rt->ov_shown_row = row;
        FM_FocusPreset_text(text, column, row, 0);
    }
    snap_log.overlays++;
    generation = rt->ov_started + 1;
    rt->ov_started = generation;
    BARRIER();
    if (start_oneshot(ms, snap_overlay_timer, &overlay_timer, &rt->ov_handle) != 0)
        rt->ov_started = generation - 1;    /* no timer: the line stays until the next one */
    BARRIER();
    if (READ(snap_graphics))
        FM_FocusPreset_redraw();
}

/* ---------------------------------------------------------- moves */

/* Append a snap-log record (patch .Lring). */
static void ring(unsigned int kind, int start, int delta, unsigned int state)
{
    struct snap_log *log = &snap_log;
    unsigned int count = log->ring_count;
    struct snap_record *record = &log->ring[count & 7];

    record->seq = (unsigned char)count;
    record->kind = (unsigned char)kind;
    record->c_rec = (unsigned char)state;
    record->direction = (unsigned char)FM_FocusPreset_direction();
    record->start = start;
    record->delta = delta;
    record->unsettled = SNAP_UNSETTLED;
    log->ring_count = count + 1;
}

void snap_double_tap_timer(void);

/* After a snap: record the start, open the double-tap window, compose the
 * text (patch .Lafter_snap). */
static void after_snap(int start, unsigned int context)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation;
    int ms;

    if (READ(rt->set_mode) == 0) {          /* a set does not open another window */
        rt->last_start = start;
        rt->last_dir = rt->snap_dir;
        rt->last_context = context;
        ms = (int)FM_ControlHold_doubleTapMs();
        if (ms != 0) {
            generation = rt->dt_started + 1;
            rt->dt_started = generation;
            rt->dt_open = generation;
            BARRIER();
            if (start_oneshot(ms, snap_double_tap_timer, &double_tap_timer, &rt->dt_handle) != 0) {
                rt->dt_started = generation - 1;    /* no timer: no window */
                rt->dt_open = 0;
            } else {
                snap_log.double_tap_windows++;
            }
        }
    }
    BARRIER();
    compose();
}

void snap_return_timer(void);

static int refuse_at(unsigned int reason, unsigned int stage)
{
    WRITE(snap_refusal_stage, stage);
    snap_log.last_refusal = reason;
    snap_log.refused++;
    show(blocked_text);
    return 0;
}

static int refuse(unsigned int reason)
{
    return refuse_at(reason, reason);
}

static int same_context(unsigned int context)
{
    return context && context == FM_FocusPreset_context();
}

/* Short press: move to the direction-aware target (patch .Lsnap). Returns the
 * handler result. */
static int snap(unsigned int state)
{
    struct snap_runtime *rt = &snap_runtime;
    struct snap_log *log = &snap_log;
    int start, target, delta, magnitude, overshoot, approach, result = 0;
    unsigned int kind = SNAP_KIND_SINGLE, generation, context = FM_FocusPreset_context();

    if (!context) return refuse_at(SNAP_REFUSED_POSITION, 11);
    if (!FM_FocusPreset_modeOk())
        return refuse_at(SNAP_REFUSED_MODE, 12);
    start = FM_FocusPreset_position();
    rt->snap_dir = FM_FocusPreset_measuredDirection();
    log->last_position = start;
    if (start < READ(snap_min_position) || start > READ(snap_max_position))
        return refuse_at(SNAP_REFUSED_POSITION, 21);
    if (!snap_current_target(&target)) return refuse_at(SNAP_REFUSED_POSITION, 22);
    delta = snap_bound_position(FM_FocusPreset_aim(target)) - start;
    log->last_delta = delta;
    if (!same_context(context) || !FM_FocusPreset_positionMatches(start))
        return refuse_at(SNAP_REFUSED_POSITION, 23);
    magnitude = delta < 0 ? -delta : delta;
    if (magnitude <= READ(snap_tolerance)) {
        log->at_target++;
        ring(SNAP_KIND_AT_TARGET, start, delta, state);
        after_snap(start, context);
        show(rt->text);
        return 1;
    }
    overshoot = READ(snap_overshoot);
    if (overshoot != 0) {
        approach = READ(snap_approach);
        if (delta * approach <= 0) {        /* would arrive from the other side */
            delta -= overshoot * approach;  /* first move overshoots past the target */
            delta = snap_bound_position(start + delta) - start;
            kind = SNAP_KIND_OVERSHOOT;
        }
    }
    if (!same_context(context)) return refuse_at(SNAP_REFUSED_POSITION, 24);
    if (!FM_FocusPreset_move(start, start + delta, state, &result))
        return refuse_at(SNAP_REFUSED_PERMISSION, 31);
    log->snaps++;
    ring(kind, start, delta, state);
    if (kind == SNAP_KIND_OVERSHOOT) {      /* schedule the return move */
        generation = rt->p2_started + 1;
        rt->p2_pending = generation;
        rt->p2_started = generation;
        rt->p2_context = context;
        BARRIER();
        if (start_oneshot(READ(snap_settle_ms), snap_return_timer, &return_timer, &rt->p2_handle) != 0) {
            rt->p2_started = generation - 1;    /* no timer: no return move */
            rt->p2_pending = 0;
            log->timer_failures++;
            BARRIER();
        }
    }
    after_snap(start, context);
    show(rt->text);
    return result;
}

/* Return move after an overshoot (patch .Lphase2). */
static int phase2(unsigned int state)
{
    int start, target, delta, result = 0;
    unsigned int kind;

    if (!same_context(snap_runtime.p2_context) || !FM_FocusPreset_modeOk())
        return 0;
    start = FM_FocusPreset_position();
    if (!snap_current_target(&target)) return 0;
    delta = snap_bound_position(FM_FocusPreset_aim(target)) - start; /* remaining distance, re-measured */
    /* Conversion can lose its lens/frame even when no return move remains.
     * Validate before accepting or recording the already-past-target case. */
    if (!same_context(snap_runtime.p2_context) || !FM_FocusPreset_positionMatches(start)) return 0;
    kind = delta * READ(snap_approach) <= 0 ? SNAP_KIND_RETURN_SKIPPED : SNAP_KIND_RETURN;
    ring(kind, start, delta, state);
    if (kind == SNAP_KIND_RETURN_SKIPPED)
        return 1;                           /* already at/past the target from this side */
    if (!same_context(snap_runtime.p2_context)) return 0;
    if (!FM_FocusPreset_move(start, start + delta, state, &result))
        return 0;
    return result;
}

/* Double tap: the position before the first snap becomes the target, in the
 * infinity-direction frame, and the lens moves back there (patch .Lset). */
static int set_target(unsigned int state)
{
    struct snap_runtime *rt = &snap_runtime;
    int target = rt->last_start, result;

    if (!same_context(rt->last_context))
        return refuse_at(SNAP_REFUSED_POSITION, 41);
    if (!FM_FocusPreset_savedTarget(target, rt->last_dir, &target))
        return refuse_at(SNAP_REFUSED_POSITION, 42);
    if (!same_context(rt->last_context))
        return refuse_at(SNAP_REFUSED_POSITION, 43);
    /* Saved targets need not use physical counter units (XPP uses mm).
     * The body validates its saved representation; movement clips later. */
    WRITE(snap_target, target);
    WRITE(snap_hyperfocal, 0);
    rt->set_mode = 1;
    FM_NativeSettingsRequestSave(&snap_settings, 0);  /* persisted by the library's timer tick */
    BARRIER();
    result = snap(state);
    rt->set_mode = 0;
    BARRIER();
    return result;
}

/* A second tap can arrive while the first native lens request is still in
 * flight. The timer task only posts this UI work; all body reads, target
 * publication and movement remain on the UI task. */
static void snap_double_tap_retry_apply(void);

#define DT_RETRY_TIMER_STOPPING UINT_MAX

/* Timer callback and UI cancellation can overlap. Ownership is claimed before
 * stopping so an old callback can never cancel a newer retry on the shared
 * lifetime timer object. */
static void double_tap_retry_stop_owned(unsigned int generation)
{
    struct snap_runtime *rt = &snap_runtime;
    if (!generation || generation == DT_RETRY_TIMER_STOPPING ||
        !__sync_bool_compare_and_swap(&rt->dt_retry_timer_owner, generation,
                                      DT_RETRY_TIMER_STOPPING))
        return;
    x70_timer_stop(&double_tap_retry_timer);
    BARRIER();
    __sync_lock_test_and_set(&rt->dt_retry_timer_owner, 0);
}

static void double_tap_retry_stop_current(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int owner = READ(rt->dt_retry_timer_owner);
    if (!owner || owner == DT_RETRY_TIMER_STOPPING ||
        !__sync_bool_compare_and_swap(&rt->dt_retry_timer_owner, owner,
                                      DT_RETRY_TIMER_STOPPING))
        return;
    x70_timer_stop(&double_tap_retry_timer);
    BARRIER();
    __sync_lock_test_and_set(&rt->dt_retry_timer_owner, 0);
}

/* UINT_MAX is the stop-in-progress sentinel; never wrap the generation into
 * it or back to an older token. Exhaustion refuses future capture retries. */
static unsigned int double_tap_retry_advance_generation(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation = READ(rt->dt_retry_generation);
    if (generation >= UINT_MAX - 1) {
        WRITE(rt->dt_retry_generation, UINT_MAX);
        return UINT_MAX;
    }
    generation++;
    WRITE(rt->dt_retry_generation, generation);
    return generation;
}

static void double_tap_retry_cancel(void)
{
    struct snap_runtime *rt = &snap_runtime;
    WRITE(rt->dt_retry_pending, 0);
    double_tap_retry_advance_generation();
    BARRIER();
    double_tap_retry_stop_current();
}

static int double_tap_retry_post(unsigned int generation)
{
    struct snap_runtime *rt = &snap_runtime;
    if (!__sync_bool_compare_and_swap(&rt->dt_retry_posted, 0, 1))
        return 1;                           /* one UI callback is already queued */
    WRITE(rt->dt_retry_posted_generation, generation);
    BARRIER();
    if (x70_menu_post(snap_double_tap_retry_apply) == 0)
        return 1;

    if (READ(rt->dt_retry_posted_generation) == generation)
        __sync_lock_test_and_set(&rt->dt_retry_posted, 0);
    snap_log.timer_failures++;
    BARRIER();
    return 0;
}

static int double_tap_retry_start(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation;

    double_tap_retry_cancel();
    generation = READ(rt->dt_retry_generation);
    if (!generation || generation == DT_RETRY_TIMER_STOPPING ||
        !__sync_bool_compare_and_swap(&rt->dt_retry_timer_owner, 0, generation)) {
        snap_log.timer_failures++;
        BARRIER();
        return 0;
    }
    WRITE(rt->dt_retry_ticks, 0);
    WRITE(rt->dt_retry_pending, generation);
    BARRIER();
    if (x70_timer_start(&double_tap_retry_timer, X70_TIMER_PERIODIC, 50,
                        snap_double_tap_retry_timer) == 0)
        return 1;
    __sync_bool_compare_and_swap(&rt->dt_retry_pending, generation, 0);
    __sync_bool_compare_and_swap(&rt->dt_retry_timer_owner, generation, 0);
    snap_log.timer_failures++;
    BARRIER();
    return 0;
}

static void snap_double_tap_retry_timer(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation = READ(rt->dt_retry_pending);
    unsigned int ticks;

    if (!generation || generation != READ(rt->dt_retry_generation) ||
        generation != READ(rt->dt_retry_timer_owner))
        return;
    ticks = __sync_add_and_fetch(&rt->dt_retry_ticks, 1);
    if (!double_tap_retry_post(generation)) {
        if (__sync_bool_compare_and_swap(&rt->dt_retry_pending, generation, 0))
            double_tap_retry_stop_owned(generation);
        return;
    }
    if (ticks >= 40)
        double_tap_retry_stop_owned(generation);
}

static void snap_double_tap_retry_apply(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation = READ(rt->dt_retry_posted_generation);
    unsigned int pending, context;

    if (READ(rt->dt_retry_posted_generation) == generation)
        __sync_lock_test_and_set(&rt->dt_retry_posted, 0);
    pending = READ(rt->dt_retry_pending);
    if (!generation || pending != generation ||
        READ(rt->dt_retry_generation) != generation) {
        /* A newer capture may have started while this stale callback waited. */
        if (pending && pending == READ(rt->dt_retry_generation) &&
            !double_tap_retry_post(pending) &&
            __sync_bool_compare_and_swap(&rt->dt_retry_pending, pending, 0))
            double_tap_retry_cancel();
        return;
    }
    if (!READ(snap_enabled) || !FM_FocusPreset_modeOk() ||
        !x70_menu_rec_without_active_menu()) {
        double_tap_retry_cancel();
        return;
    }
    context = FM_FocusPreset_context();
    if (context && context != READ(rt->last_context)) {
        double_tap_retry_cancel();
        refuse(SNAP_REFUSED_POSITION);
        return;
    }
    if (READ(rt->dt_retry_ticks) >= 40) {
        double_tap_retry_cancel();
        refuse(SNAP_REFUSED_POSITION);
        return;
    }
    if (!context || !FM_FocusPreset_recIdle())
        return;

    /* set_target and snap retain their existing context/position guards. */
    double_tap_retry_cancel();
    if (!same_context(rt->last_context)) {
        refuse(SNAP_REFUSED_POSITION);
        return;
    }
    snap_log.sets++;
    set_target(FM_FocusPreset_recState());
}

/* ---------------------------------------------------------- boot */

/* What the mark shows now, asked on the overlay render task. A target the
 * body can name brings its triangle; without one the last label stays. */
static int mark(struct FM_FocusPresetMark *out)
{
    struct snap_runtime *rt = &snap_runtime;
    snap_log.draws++;
    if (FM_FEATURE_HIDDEN() || READ(snap_enabled) != 1 || !READ(snap_graphics)) return 0;
    out->state = READ(rt->ov_fired) == READ(rt->ov_started) ? FM_FocusPresetMark_ARMED : READ(rt->gfx_kind);
    out->hyperfocal = !!(READ(snap_hyperfocal) || READ(snap_hyperfocal_once));
#ifdef FM_SNAP_DIAGNOSTIC_REFUSAL_CODES
    /* Opt-in diagnostic builds expose the refusal site using the existing
     * glyph atlas; normal images retain the target label in the red state. */
    if (out->state == FM_FocusPresetMark_BLOCKED && READ(snap_refusal_stage)) {
        static char code[4];
        unsigned int stage = READ(snap_refusal_stage), i = 0;
        if (stage > 99) stage = 99;
        code[i++] = 'F';
        if (stage >= 10) code[i++] = (char)('0' + stage / 10);
        code[i++] = (char)('0' + stage % 10);
        code[i] = 0;
        out->label = code;
        out->hyperfocal = 0;
        return 1;
    }
#endif
    if (READ(snap_use_distance_table) && FM_FocusPreset_hasTargetText())
        return snap_current_target(&out->target);
    out->label = snap_distance_label;
    return 1;
}

static int claims(void)
{
    /* Q, AE-L or AF-L bound to SNAP FOCUS acts only in MF (and on a focus lock, whose release stock owns).
     * In AF-S/AF-C the press stays the button's stock function: the engine's non-MF fallback,
     * native instant AF (the X70's AE-L/AF-L rows), opened FACE/EYE DETECTION on the X-T2 4.41 when Q
     * carried it (camera, 2026-11-15), and a Quick Menu button has no instant-AF meaning there. */
    if (FM_FEATURE_HIDDEN()) return 0;      /* HIDE FEATURES: a hidden SNAP FOCUS leaves the button stock */
    if (!FM_FocusPreset_tracksPosition()) return READ(snap_enabled) && FM_FocusPreset_modeOk();
    return FM_FocusPreset_modeOk() || FM_FocusPreset_focusLocked();
}
static struct FM_ControlHold hold = {.action = "snap_focus", .phase = snap_trigger_phase, .claims = claims};

static void start(void)
{
    if (!FM_FocusPreset_available()) return;
    FM_ControlHold_register(&hold);
    if (FM_FocusPreset_tracksPosition()) FM_FocusPresetMark_start(mark);
}
FM_ON(FM_BootScreenOn, start);

/* ---------------------------------------------------------- trigger lifetime */
void snap_trigger_phase(enum x70_trigger_phase phase, unsigned int key)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int window, context;
    int candidate, target;
    if (!FM_FocusPreset_tracksPosition()) {
        /* One request at the press; no tap or hold to tell apart. */
        if (phase == X70_TRIGGER_PRESS && READ(snap_enabled) && snap_current_target(&target))
            FM_FocusPreset_request(target);
        return;
    }
    if (phase != X70_TRIGGER_PRESS && key != rt->key) return;
    if (phase == X70_TRIGGER_PRESS && rt->pending && rt->key != key) {
        snap_log.refused++;
        return;
    }
    /* This input was consumed by bindings. Native REC dispatch must not see
     * a second physical key when the action submits its own request. */
    FM_FocusPreset_consumeInput();
    if (phase == X70_TRIGGER_CANCEL) {
        double_tap_retry_cancel();
        if (rt->held && FM_FocusPreset_uiMode() == 3) FM_FocusPreset_instantAf(1, key);
        rt->pending = rt->held = rt->dt_candidate = rt->dt_candidate_window = 0;
        return;
    }
    if (phase == X70_TRIGGER_PRESS) {
        /* A new physical gesture retires any queued capture first. */
        double_tap_retry_cancel();
        rt->key = key;
        context = FM_FocusPreset_pressContext();
        rt->press_context = context;
        snap_log.presses++;
        rt->pending = 1;
        rt->held = 0;
        rt->p2_pending = 0;
        window = rt->dt_open;
        candidate = window && rt->dt_fired < window && READ(snap_enabled) &&
            FM_FocusPreset_modeOk() && x70_menu_rec_without_active_menu() &&
            !FM_FocusPreset_focusLocked();
        rt->dt_candidate = candidate;
        rt->dt_candidate_window = candidate ? window : 0;
        rt->dt_open = 0;
        /* A press while focus is locked releases the lock, as stock. */
        if (FM_FocusPreset_focusLocked()) {
            rt->held = 1;
            snap_log.forwarded_presses++;
            FM_FocusPreset_instantAf(0, key);
            return;
        }
        if (!FM_FocusPreset_recIdle() && !candidate) { rt->pending = 0; return; }
        if (!READ(snap_enabled) || !FM_FocusPreset_modeOk()) {
            rt->held = 1;
            snap_log.forwarded_presses++;
            FM_FocusPreset_instantAf(0, key);
        } else snap_log.armed++;
        return;
    }
    if (!rt->pending) return;
    if (phase == X70_TRIGGER_HOLD) {
        /* A hold belongs to native instant AF, never to the capture retry. */
        rt->dt_candidate = rt->dt_candidate_window = 0;
        /* HOLD forwards native instant AF; if no accepted press frame existed,
         * let stock initialize its own AF state. A captured context still has
         * to match, and short-press movement keeps its strict context gate. */
        if (!rt->held && rt->press_context && !same_context(rt->press_context)) {
            rt->pending = rt->dt_candidate = 0;
            refuse(SNAP_REFUSED_POSITION);
            return;
        }
        if (!rt->held && FM_FocusPreset_recIdle()) {
            rt->held = 1;
            snap_log.holds++;
            FM_FocusPreset_instantAf(0, key);
        }
        return;
    }
    if (phase != X70_TRIGGER_RELEASE) return;
    rt->pending = 0;
    snap_log.releases++;
    if (rt->held) {
        rt->held = 0;
        snap_log.forwarded_releases++;
        if (FM_FocusPreset_uiMode() == 3) FM_FocusPreset_instantAf(1, key);
        return;
    }
    if (rt->dt_candidate) {
        window = rt->dt_candidate_window;
        rt->dt_candidate = rt->dt_candidate_window = 0;
        if (!window || !READ(snap_enabled) ||
            !FM_FocusPreset_modeOk() || !x70_menu_rec_without_active_menu()) {
            double_tap_retry_cancel();
            refuse(SNAP_REFUSED_MODE);
            return;
        }
        context = FM_FocusPreset_context();
        if ((rt->press_context && rt->press_context != rt->last_context) ||
            (context && context != rt->last_context)) {
            double_tap_retry_cancel();
            refuse(SNAP_REFUSED_POSITION);
            return;
        }
        snap_log.short_presses++;
        if (context == rt->last_context && FM_FocusPreset_recIdle() &&
            same_context(rt->last_context)) {
            snap_log.sets++;
            set_target(FM_FocusPreset_recState());
        } else if (!double_tap_retry_start()) {
            refuse(SNAP_REFUSED_POSITION);
        }
        return;
    }
    if (!FM_FocusPreset_recIdle()) return;
    if (!same_context(rt->press_context)) {
        rt->dt_candidate = 0;
        refuse_at(SNAP_REFUSED_POSITION, rt->press_context ? 14 : 13);
        return;
    }
    snap_log.short_presses++;
    snap(FM_FocusPreset_recState());
}

/* Provider-side exception: admit an otherwise busy input only while the
 * original first-snap double-tap window and Snap's MF/REC policy are live.
 * The phase handler still rejects a changed accepted-frame context. */
int snap_trigger_double_tap_available(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int window = READ(rt->dt_open);
    if (!window || READ(rt->dt_fired) >= window || !READ(snap_enabled) ||
        !FM_FocusPreset_modeOk() || !x70_menu_rec_without_active_menu() ||
        FM_FocusPreset_focusLocked())
        return 0;
    return 1;
}

/* One snap to the hyperfocal distance of the current aperture, for the
 * zone-focus SET HYPERFOCAL action: the same permission, move and badge as a
 * short press, whether or not SNAP FOCUS is enabled. Returns 0 when REC is
 * not idle or the snap was refused. */
int snap_request_hyperfocal(void)
{
    int result, target;

    if (!FM_FocusPreset_tracksPosition()) {
        /* One request to stock; the saved distance and the HYPERFOCAL choice stay. */
        WRITE(snap_hyperfocal_once, 1);
        result = snap_current_target(&target) && FM_FocusPreset_request(target);
        WRITE(snap_hyperfocal_once, 0);
        return result;
    }
    if (!FM_FocusPreset_recIdle())
        return 0;
    WRITE(snap_hyperfocal_once, 1);
    BARRIER();
    result = snap(FM_FocusPreset_recState());
    WRITE(snap_hyperfocal_once, 0);
    BARRIER();
    compose();
    return result;
}

void snap_trigger_tap(void)
{
    snap_trigger_phase(X70_TRIGGER_PRESS, 0);
    snap_trigger_phase(X70_TRIGGER_RELEASE, 0);
}

/* Return movement is submitted on the UI task, never on the timer task. */
static void snap_return_apply(void)
{
    struct snap_runtime *rt = &snap_runtime;
    if (rt->p2_pending && rt->p2_pending == rt->p2_fired) {
        rt->p2_pending = 0;
        if (READ(snap_enabled) && FM_FocusPreset_recIdle()) {
            FM_FocusPreset_consumeInput();
            phase2(FM_FocusPreset_recState());
        }
    }
}
void snap_return_timer(void)
{
    struct snap_runtime *rt = &snap_runtime;
    unsigned int generation = ++rt->p2_fired;
    if (rt->p2_pending == generation && x70_menu_post(snap_return_apply)) {
        rt->p2_pending = 0;
        snap_log.timer_failures++;
    }
}

/* Overlay clear; only for the newest line (patch overlay_timer_common). Also
 * records the settled position of the newest snap record. */
void snap_overlay_timer(void)
{
    struct snap_runtime *rt = &snap_runtime;
    struct snap_record *record;
    unsigned int generation = rt->ov_fired + 1, count;

    rt->ov_fired = generation;
    if (generation == rt->ov_started) {
        count = snap_log.ring_count;
        if (count != 0) {
            record = &snap_log.ring[(count - 1) & 7];
            record->settled.position = FM_FocusPreset_rawPosition();
            record->settled.direction = (unsigned char)FM_FocusPreset_direction();
            record->settled.moving = FM_FocusPreset_moving();
        }
        if (READ(snap_graphics))
            FM_FocusPreset_redraw();  /* back to the armed badge */
        else
            FM_FocusPreset_text(blank_text, rt->ov_shown_column, rt->ov_shown_row, 1);
    }
    BARRIER();
}

/* Double-tap window closes (patch dt_timer_common). */
void snap_double_tap_timer(void)
{
    snap_runtime.dt_fired++;
    BARRIER();
}
