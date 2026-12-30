/* XPP native event bindings: position/status refresh, initialization, reset and motion. Other cache
 * writers, calibration/attachment events and writer serialization must be
 * qualified before enrolling a production Snap action. */
#include "x70mod.h"
#include "fm_hook.h"
#include "readback_hooks.h"

extern volatile unsigned char ui_mode;
extern unsigned int dispatch_current_task(void);
/* Optional consumer: isolated readback builds need not link the window cache. */
extern int FM_FocusXpp_targetPrepare(void) __attribute__((weak));
extern int lens_cached_focus_position(void);
extern unsigned int lens_focus_status(void);
extern unsigned int lens_focus_unavailable(void);
extern int lens_profile_is_valid(int profile);
extern volatile unsigned int lens_focus_profile;
extern volatile unsigned int lens_reference_context;
extern volatile unsigned char lens_iris_profile_code;
extern volatile unsigned char lens_focus_direction_code;
extern unsigned int lens_normalize_mapping_profile(unsigned int code);
extern unsigned int lens_mapping_profile_count(void);
extern char lens_focus_completion_query_return[];
extern char lens_focus_error_completion_query_return[];
extern char lens_event9_reset_flags_return[];
extern volatile unsigned char lens_link_reset_pending;
extern volatile unsigned char lens_link_reset_ready;
extern volatile unsigned char lens_focus_cache_invalid;
/* A target header names the lens task and the reply buffer's fields (xt20-211.h, xt2-441.h). */
extern volatile unsigned char lens_driver_reply[XPP_LENS_REPLY_BYTES];
#define CHECK_REPLY_BYTE(field) \
    _Static_assert((field) < XPP_LENS_REPLY_BYTES, #field " is outside the XPP lens reply")
CHECK_REPLY_BYTE(XPP_LENS_REPLY_STATUS);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_PROFILE);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_FOCUS_ERROR);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_ZOOM_ERROR);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_POLL_ERROR);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_RESET_PROFILE);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_RESET_FOCUS);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_RESET_IRIS);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_BROAD_ERROR_1);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_BROAD_ERROR_2);
CHECK_REPLY_BYTE(XPP_LENS_REPLY_BROAD_ERROR_3);
#ifdef XPP_LENS_REPLY_RESET_EXTRA
CHECK_REPLY_BYTE(XPP_LENS_REPLY_RESET_EXTRA);
#endif
#undef CHECK_REPLY_BYTE

/* The position halfword of the reply; its error byte is XPP_LENS_REPLY_FOCUS_ERROR. */
struct snap_position_reply {
    short position;
};
extern volatile struct snap_position_reply lens_focus_reply;

static int reply_resets_readback(void)
{
    if (lens_driver_reply[XPP_LENS_REPLY_RESET_PROFILE] ||
        lens_driver_reply[XPP_LENS_REPLY_RESET_FOCUS] ||
        lens_driver_reply[XPP_LENS_REPLY_RESET_IRIS]) return 1;
#ifdef XPP_LENS_REPLY_RESET_EXTRA
    return lens_driver_reply[XPP_LENS_REPLY_RESET_EXTRA] != 0;
#else
    return 0;
#endif
}

X70_SHARED struct FM_FocusReadback snap_xpp_readback;
/* Other tasks can report invalidation, but only the lens task owns the lifecycle
 * writer. The atomic flag blocks UI readers until that writer resets it. */
X70_SHARED unsigned int snap_xpp_readback_dirty;
X70_SHARED unsigned int snap_xpp_readback_profile;
X70_SHARED unsigned int snap_xpp_readback_iris;
X70_SHARED unsigned int snap_xpp_readback_native_context;
X70_SHARED unsigned int snap_xpp_readback_direction;
/* Last epoch with an accepted reply, retained only across a transient query.
 * Motion and reset clear this lease before invalidating the readback. */
X70_SHARED unsigned int snap_xpp_readback_gesture_epoch;

static int normal_mode(void) { unsigned int mode = ui_mode; return mode >= 3 && mode <= 6; }

static int native_idle(void)
{
    return !lens_focus_status() && !lens_focus_cache_invalid && !lens_focus_unavailable();
}

static void readback_reset(void)
{
    __atomic_store_n(&snap_xpp_readback_gesture_epoch, 0, __ATOMIC_RELEASE);
    FM_FocusReadback_reset(&snap_xpp_readback);
}

static void readback_invalidate(void)
{
    __atomic_store_n(&snap_xpp_readback_gesture_epoch, 0, __ATOMIC_RELEASE);
    FM_FocusReadback_invalidate(&snap_xpp_readback);
}

struct snap_query {
    struct FM_FocusReadbackTicket ticket;
    unsigned int profile, iris, native_context, direction;
    int tracked, idle;
};

/* Only a pinned focused-query call from one of the two lens-task completion
 * handlers can leave a ticket pending for its enclosing completion hook. No active stack pointer or
 * cross-mode scope flag is retained. The lens task owns this receipt as well as
 * the readback writer. An abandoned ticket is reset by the next query. */
X70_SHARED struct {
    struct snap_query query;
    int accepted, position;
} snap_xpp_completion_reply;

static void query_begin(struct snap_query *query)
{
    /* Hide the old sample before clearing a dirty flag. Otherwise a reader
     * could observe dirty==0 with valid==1 before reset consumes the event. */
    __atomic_store_n(&snap_xpp_readback.valid, 0, __ATOMIC_RELEASE);
    query->profile = lens_focus_profile;
    query->iris = lens_iris_profile_code;
    query->native_context = lens_reference_context;
    query->direction = lens_focus_direction_code;
    if (__atomic_exchange_n(&snap_xpp_readback_dirty, 0, __ATOMIC_ACQ_REL) ||
        !__atomic_load_n(&snap_xpp_readback.epoch, __ATOMIC_RELAXED) ||
        __atomic_load_n(&snap_xpp_readback.pending, __ATOMIC_ACQUIRE) || query->profile !=
        __atomic_load_n(&snap_xpp_readback_profile, __ATOMIC_ACQUIRE) ||
        query->iris != __atomic_load_n(&snap_xpp_readback_iris, __ATOMIC_ACQUIRE) ||
        query->native_context !=
        __atomic_load_n(&snap_xpp_readback_native_context, __ATOMIC_ACQUIRE))
        readback_reset();
    __atomic_store_n(&snap_xpp_readback_profile, query->profile, __ATOMIC_RELEASE);
    __atomic_store_n(&snap_xpp_readback_iris, query->iris, __ATOMIC_RELEASE);
    __atomic_store_n(&snap_xpp_readback_native_context, query->native_context, __ATOMIC_RELEASE);
    __atomic_store_n(&snap_xpp_readback_direction, query->direction, __ATOMIC_RELEASE);
    query->tracked = FM_FocusReadback_begin(&snap_xpp_readback, &query->ticket);
    query->idle = native_idle();
}

/* Called only after the caller rechecks normal mode. A context/profile change
 * discards this query; its replacement must start in the new stable context. */
static void query_finish(struct snap_query *query, int accepted, int position)
{
    if (__atomic_exchange_n(&snap_xpp_readback_dirty, 0, __ATOMIC_ACQ_REL) ||
        query->profile != lens_focus_profile || query->iris != lens_iris_profile_code ||
        query->native_context != lens_reference_context)
        readback_reset();
    /* A changed direction loses this query, not the calibration epoch: a
     * later accepted position can use the new frame while double-tap capture
     * still converts its earlier position with the earlier direction. */
    if (query->direction != lens_focus_direction_code) accepted = 0;
    if (query->tracked &&
        FM_FocusReadback_finish(&snap_xpp_readback, &query->ticket,
            query->idle && native_idle() && accepted, position)) {
        __atomic_store_n(&snap_xpp_readback_gesture_epoch, query->ticket.epoch, __ATOMIC_RELEASE);
        if (ui_mode == 3 && FM_FocusXpp_targetPrepare)
            (void)FM_FocusXpp_targetPrepare();
    }
}

void snap_xpp_refresh_hook_stock(void);
int snap_xpp_refresh_hook(unsigned int *args)
{
    struct snap_query query;
    unsigned int result;
    int position, accepted, completion;
    /* In other modes/tasks only the displaced stock path runs. No mod write,
     * request, waiting or reply inspection is performed here. */
    if (!normal_mode() || dispatch_current_task() != XPP_LENS_TASK) return 0;
    completion = args[-1] == (unsigned int)lens_focus_completion_query_return ||
        args[-1] == (unsigned int)lens_focus_error_completion_query_return;
    query_begin(&query);
    /* Completion itself clears busy only AFTER this query returns. Its
     * accepted reply may be published then, provided the enclosing hook
     * proves native idle and the ticket/frame still match. Status2, invalid
     * cache or unavailable link never receive this allowance. */
    if (completion && lens_focus_status() == 1 && !lens_focus_cache_invalid &&
        !lens_focus_unavailable()) query.idle = 1;
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_refresh_hook, unsigned int (unsigned int))(args[0]);
    /* The native wait may yield across a mode change. Leave the pending
     * sample invalid there; the next normal refresh resets its old context. */
    if (!normal_mode()) { args[0] = result; return 1; }
    position = lens_focus_reply.position;
    accepted = result == 0 && !lens_driver_reply[XPP_LENS_REPLY_FOCUS_ERROR] && position != -32768 &&
               lens_cached_focus_position() == position;
    if (completion && query.tracked) {
        snap_xpp_completion_reply.query = query;
        snap_xpp_completion_reply.accepted = accepted;
        snap_xpp_completion_reply.position = position;
    } else query_finish(&query, accepted, position);
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_refresh_focus_position, snap_xpp_refresh_hook);

void snap_xpp_completion_hook_stock(void);
int snap_xpp_completion_hook(unsigned int *args)
{
    unsigned int before, result;
    if (!normal_mode() || dispatch_current_task() != XPP_LENS_TASK) return 0;
    before = __atomic_load_n(&snap_xpp_readback.serial, __ATOMIC_RELAXED);
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_completion_hook,
        unsigned int (unsigned int, int, unsigned int))(args[0], (int)args[1], args[2]);
    if (!normal_mode()) { args[0] = result; return 1; }
    /* Early errors also clear busy, so idle alone proves nothing. Require
     * the new ticket produced by THIS stock completion's focused query.
     * query_finish rejects reset/motion/dirty/frame changes across its wait
     * and checks idle after stock has cleared busy. No additional lens query
     * or native cache write is introduced. Serial never wraps. */
    if (snap_xpp_completion_reply.query.tracked &&
        snap_xpp_completion_reply.query.ticket.serial > before)
        query_finish(&snap_xpp_completion_reply.query,
            snap_xpp_completion_reply.accepted &&
                lens_cached_focus_position() == snap_xpp_completion_reply.position,
            snap_xpp_completion_reply.position);
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_complete_focus_move, snap_xpp_completion_hook);

void snap_xpp_error_completion_hook_stock(void);
int snap_xpp_error_completion_hook(unsigned int *args)
{
    unsigned int before, result;
    if (!normal_mode() || dispatch_current_task() != XPP_LENS_TASK) return 0;
    before = __atomic_load_n(&snap_xpp_readback.serial, __ATOMIC_RELAXED);
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_error_completion_hook,
        unsigned int (void))();
    if (!normal_mode()) { args[0] = result; return 1; }
    /* The native event-error recovery path can also make a focused query and
     * then clear busy. Consume only a new ticket left by its pinned query
     * return; early/error exits cannot reuse an earlier completion receipt. */
    if (snap_xpp_completion_reply.query.tracked &&
        snap_xpp_completion_reply.query.ticket.serial > before)
        query_finish(&snap_xpp_completion_reply.query,
            snap_xpp_completion_reply.accepted &&
                lens_cached_focus_position() == snap_xpp_completion_reply.position,
            snap_xpp_completion_reply.position);
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_complete_focus_move_error, snap_xpp_error_completion_hook);


void snap_xpp_refresh_all_hook_stock(void);
int snap_xpp_refresh_all_hook(unsigned int *args)
{
    struct snap_query query;
    unsigned int result;
    int position, accepted;
    if (!normal_mode() || dispatch_current_task() != XPP_LENS_TASK) return 0;
    query_begin(&query);
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_refresh_all_hook, unsigned int (void))();
    if (!normal_mode()) { args[0] = result; return 1; }
    position = lens_focus_reply.position;
    /* The broad refresh checks several replies before accepting a position,
     * and can clear it afterward on invalid flags. Preserve its raw r0 result;
     * this function has no useful success return to use as a validity signal. */
    accepted = !lens_driver_reply[XPP_LENS_REPLY_STATUS] &&
        !lens_driver_reply[XPP_LENS_REPLY_BROAD_ERROR_1] &&
        !lens_driver_reply[XPP_LENS_REPLY_FOCUS_ERROR] &&
        !lens_driver_reply[XPP_LENS_REPLY_BROAD_ERROR_2] &&
        !lens_driver_reply[XPP_LENS_REPLY_ZOOM_ERROR] &&
        !lens_driver_reply[XPP_LENS_REPLY_POLL_ERROR] &&
        !lens_driver_reply[XPP_LENS_REPLY_BROAD_ERROR_3] &&
        !reply_resets_readback() &&
        lens_profile_is_valid(lens_driver_reply[XPP_LENS_REPLY_PROFILE]) && position != -32768 &&
        lens_cached_focus_position() == position;
    query_finish(&query, accepted, position);
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_refresh_cached_state, snap_xpp_refresh_all_hook);

void snap_xpp_status_hook_stock(void);
int snap_xpp_status_hook(unsigned int *args)
{
    struct snap_query query;
    struct FM_FocusReadbackSample previous;
    unsigned int result;
    int have_previous;
    if (!normal_mode() || dispatch_current_task() != XPP_LENS_TASK) return 0;
    have_previous = FM_FocusXpp_readbackSnapshot(&previous);
    query_begin(&query);
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_status_hook, unsigned int (void))();
    /* A status poll does not supply a new position. Preserve a good sample
     * across ordinary polls, but invalidate even a same-value cache reset.
     * While stock waits the sample is unavailable; a mode departure leaves
     * it pending so a later normal refresh resets the abandoned context. */
    if (!normal_mode()) { args[0] = result; return 1; }
    if (reply_resets_readback())
        readback_reset();
    query_finish(&query, query.tracked && have_previous && !lens_driver_reply[XPP_LENS_REPLY_POLL_ERROR] &&
        previous.context == query.ticket.epoch &&
        lens_cached_focus_position() == previous.position,
        have_previous ? previous.position : 0);
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_refresh_status, snap_xpp_status_hook);

#ifdef XPP_LENS_ZOOM_REFRESH
void snap_xpp_zoom_refresh_hook_stock(void);
int snap_xpp_zoom_refresh_hook(unsigned int *args)
{
    struct snap_query query;
    struct FM_FocusReadbackSample previous;
    unsigned int result;
    int have_previous, clean, valid_profile;
    /* Only the lens task in normal operating modes owns the zoom reply lifecycle.
     * Other calls execute the displaced body without touching mod state. */
    if (!normal_mode() || dispatch_current_task() != XPP_LENS_TASK) return 0;
    have_previous = FM_FocusXpp_readbackSnapshot(&previous);
    query_begin(&query);
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_zoom_refresh_hook, unsigned int (void))();
    /* A native wait can yield across a mode transition. Keep the sample
     * unavailable and let the next normal query reset this abandoned ticket. */
    if (!normal_mode()) { args[0] = result; return 1; }
    clean = result == 0 && !lens_driver_reply[XPP_LENS_REPLY_STATUS] && !lens_driver_reply[XPP_LENS_REPLY_ZOOM_ERROR];
    valid_profile = clean && lens_profile_is_valid(lens_driver_reply[XPP_LENS_REPLY_PROFILE]);
    /* Stock returns zero after clearing an invalid raw profile. The stored
     * profile can already be zero, so its value alone cannot signal the reset. */
    if (clean && !valid_profile) {
        readback_reset();
    } else {
        query_finish(&query, clean && valid_profile && query.tracked &&
            have_previous && previous.context == query.ticket.epoch &&
            lens_cached_focus_position() == previous.position,
            have_previous ? previous.position : 0);
    }
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_refresh_zoom_position, snap_xpp_zoom_refresh_hook);
#endif

int snap_xpp_reset_hook(unsigned int *args)
{
    (void)args;
    if (normal_mode()) {
        if (dispatch_current_task() == XPP_LENS_TASK) readback_reset();
        else __atomic_store_n(&snap_xpp_readback_dirty, 1, __ATOMIC_RELEASE);
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(lens_reset_cached_state, snap_xpp_reset_hook);

/* The asynchronous link worker also has a reset entry which clears the lens
 * service buffers without calling lens_reset_cached_state. Reuse the same
 * task-aware invalidation policy: the lens task resets now; another task marks the
 * sample dirty for the next owner query. */
int snap_xpp_link_service_reset_hook(unsigned int *args)
{
    return snap_xpp_reset_hook(args);
}
FM_HOOK_ENTRY_ARGS(lens_reset_link_service, snap_xpp_link_service_reset_hook);

/* This helper calls an optional synchronous callback. For event 9 the caller
 * resumes at c87488, forms the flag base and reads two reset bytes. Inspect
 * them after the callback returns and before the native branch, so callback
 * changes are included and later reset callbacks cannot race invalidation. */
void snap_xpp_link_event_notify_hook_stock(void);
int snap_xpp_link_event_notify_hook(unsigned int *args)
{
    unsigned int result;
    /* Only the verified 0x4020 call which returns to the event-9 reset flags
     * can affect the mod. Every other caller, event and mode uses the exact
     * stock entry path without an extra call or task query. */
    if (!normal_mode() || args[-1] != (unsigned int)lens_event9_reset_flags_return ||
        args[0] != 0x4020) return 0;
    result = FM_ENTRY_ARGS_STOCK(snap_xpp_link_event_notify_hook,
        unsigned int (unsigned int, unsigned int))(args[0], args[1]);
    if (normal_mode() && lens_link_reset_pending != 0 && lens_link_reset_ready == 1)
        (void)snap_xpp_reset_hook(args);
    args[0] = result;
    return 1;
}
FM_HOOK_ENTRY_ARGS(lens_notify_link_service_event, snap_xpp_link_event_notify_hook);

/* The projection path can rewrite the cached actuator position without a
 * fresh lens reply. Treat it as a lifecycle change even when the projected
 * halfword happens to equal the previous cache value. */
int snap_xpp_projection_hook(unsigned int *args)
{
    return snap_xpp_reset_hook(args);
}
FM_HOOK_ENTRY_ARGS(lens_project_cached_position, snap_xpp_projection_hook);

int snap_xpp_init_hook(unsigned int *args) { return snap_xpp_reset_hook(args); }
FM_HOOK_ENTRY_ARGS(lens_initialize_service, snap_xpp_init_hook);
int snap_xpp_reply_reset_hook(unsigned int *args) { return snap_xpp_reset_hook(args); }
FM_HOOK_ENTRY_ARGS(lens_initialize_reply_state, snap_xpp_reply_reset_hook);

/* Entry invalidation catches a context changing away and back between UI
 * reads. Same-value updates preserve compatibility; an explicit reset does not.
 * These hooks pass through to the displaced stock bodies without replacing
 * their threshold/hysteresis classification or request behavior. */
int snap_xpp_context_set_hook(unsigned int *args)
{
    if (args[0] != lens_reference_context) return snap_xpp_reset_hook(args);
    return 0;
}
FM_HOOK_ENTRY_ARGS(lens_set_reference_context, snap_xpp_context_set_hook);
int snap_xpp_context_update_hook(unsigned int *args)
{
    return snap_xpp_context_set_hook(args);
}
FM_HOOK_ENTRY_ARGS(lens_update_reference_context, snap_xpp_context_update_hook);
int snap_xpp_context_reset_hook(unsigned int *args) { return snap_xpp_reset_hook(args); }
FM_HOOK_ENTRY_ARGS(lens_reset_reference_context, snap_xpp_context_reset_hook);

int snap_xpp_motion_hook(unsigned int *args)
{
    (void)args;
    if (normal_mode()) {
        if (dispatch_current_task() == XPP_LENS_TASK) readback_invalidate();
        else __atomic_store_n(&snap_xpp_readback_dirty, 1, __ATOMIC_RELEASE);
    }
    return 0;
}
FM_HOOK_ENTRY_ARGS(lens_submit_focus_target, snap_xpp_motion_hook);

static int published_context_matches(void)
{
    return lens_focus_profile == __atomic_load_n(&snap_xpp_readback_profile, __ATOMIC_ACQUIRE) &&
        lens_iris_profile_code == __atomic_load_n(&snap_xpp_readback_iris, __ATOMIC_ACQUIRE) &&
        lens_reference_context ==
        __atomic_load_n(&snap_xpp_readback_native_context, __ATOMIC_ACQUIRE) &&
        lens_focus_direction_code ==
        __atomic_load_n(&snap_xpp_readback_direction, __ATOMIC_ACQUIRE);
}

unsigned int FM_FocusXpp_gestureContext(void)
{
    struct FM_FocusReadbackSample accepted;
    unsigned int epoch;
    if (ui_mode != 3 || dispatch_current_task() != FM_CAMERA_UI_TASK ||
        __atomic_load_n(&snap_xpp_readback_dirty, __ATOMIC_ACQUIRE) || !native_idle()) return 0;
    if (FM_FocusXpp_readbackSnapshot(&accepted)) return accepted.context;

    /* An ordinary lens-task query hides the accepted sample while stock waits.
     * A press can retain only that same epoch, and only if it had an accepted
     * sample before this query and no reset or motion invalidated the lease. */
    epoch = __atomic_load_n(&snap_xpp_readback.epoch, __ATOMIC_ACQUIRE);
    if (!epoch || __atomic_load_n(&snap_xpp_readback_gesture_epoch, __ATOMIC_ACQUIRE) != epoch ||
        !__atomic_load_n(&snap_xpp_readback.pending, __ATOMIC_ACQUIRE) ||
        !published_context_matches() || __atomic_load_n(&snap_xpp_readback_dirty, __ATOMIC_ACQUIRE) ||
        !native_idle()) return 0;
    if (epoch != __atomic_load_n(&snap_xpp_readback.epoch, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&snap_xpp_readback_gesture_epoch, __ATOMIC_ACQUIRE) != epoch ||
        !__atomic_load_n(&snap_xpp_readback.pending, __ATOMIC_ACQUIRE) ||
        !published_context_matches() || __atomic_load_n(&snap_xpp_readback_dirty, __ATOMIC_ACQUIRE) ||
        !native_idle()) return 0;
    return epoch;
}

int FM_FocusXpp_readbackSnapshot(struct FM_FocusReadbackSample *sample)
{
    struct FM_FocusReadbackSample candidate, confirmed;
    if (!sample || !normal_mode() || __atomic_load_n(&snap_xpp_readback_dirty, __ATOMIC_ACQUIRE) ||
        !FM_FocusReadback_read(&snap_xpp_readback, &candidate) ||
        !native_idle() || lens_cached_focus_position() != candidate.position ||
        !published_context_matches() ||
        !normal_mode() || !FM_FocusReadback_read(&snap_xpp_readback, &confirmed) ||
        candidate.context != confirmed.context || candidate.serial != confirmed.serial ||
        candidate.position != confirmed.position ||
        !published_context_matches() ||
        __atomic_load_n(&snap_xpp_readback_dirty, __ATOMIC_ACQUIRE))
        return 0;
    *sample = candidate;
    return 1;
}

int FM_FocusXpp_frameSnapshot(struct FM_FocusXppFrameSample *sample)
{
    struct FM_FocusReadbackSample position, confirmed;
    struct FM_FocusXppFrameSample candidate;
    unsigned int iris_code;
    if (!sample || !FM_FocusXpp_readbackSnapshot(&position)) return 0;
    candidate.context = position.context;
    candidate.serial = position.serial;
    candidate.frame.position = position.position;
    candidate.frame.direction = lens_focus_direction_code;
    iris_code = lens_iris_profile_code;
    candidate.frame.context = lens_reference_context;
    if (candidate.frame.direction > 1) return 0; /* reset2 is unknown */
    candidate.frame.iris = lens_normalize_mapping_profile(iris_code);
    if (candidate.frame.iris >= lens_mapping_profile_count() ||
        !FM_FocusXpp_readbackSnapshot(&confirmed) ||
        confirmed.context != position.context || confirmed.serial != position.serial ||
        confirmed.position != position.position || iris_code != lens_iris_profile_code ||
        candidate.frame.direction != lens_focus_direction_code ||
        candidate.frame.context != lens_reference_context) return 0;
    *sample = candidate;
    return 1;
}
