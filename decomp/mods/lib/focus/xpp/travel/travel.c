/* Stock keeps a contrast search between two focus positions, which one function
 * writes at the start of a search and again while it runs. Phase detection and
 * the frames of a continuous AF burst send the lens a target instead. A limit
 * narrows the first and holds the second. When a search ends, stock drives the lens to
 * the position in its results, also after a miss: that is where a miss is sent
 * somewhere else.
 *
 * Stock measures positions in two frames, one for each direction of the last lens
 * move. In both a nearer distance is a larger position. */
/* Runs in stock's own tasks, inside a hook: no VFP or NEON. */
#if defined(A7_CARD_TARGET) && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#pragma GCC optimize("no-tree-loop-distribute-patterns")
#endif
#include "x70mod.h"
#include "../../include/fm_focus_travel.h"

enum {
    UI_REC = 3, DRIVE_MOVIE = 0x2c,
    FOCUS_MANUAL = 0, FOCUS_SINGLE_FIRST = 1, FOCUS_SINGLE_LAST = 4,
    INFINITY_DISTANCE = 0xffff, LAST_DISTANCE = 100,
    DISTANCE_TABLE_OFF = 0x1a0009,              /* configuration key: 1 when stock ignores its table */
    CANONICAL = 1,                              /* the direction of the contrast search's positions */
    /* contrast search state */
    SEARCH_PROFILE = 0xe, SEARCH_CONTEXT = 0x84, SEARCH_IRIS = 0x5e0,
    SEARCH_FAR_STOP = 0xd92, SEARCH_NEAR_STOP = 0xd94,
    SEARCH_LENS_CLASS = 0x11b6, CLASS_LIMITER = 0xc,    /* a lens with a focus limiter switch of its own */
    /* contrast search results */
    RESULT_TARGET = 0x8e, RESULT_FOCUSED = 0x190, RESULT_MISSED = 0x191, RESULT_DIRECTION = 0x192,
    PLAN_STEP = 1, STEP_ENDED = 3,
    /* phase detection state */
    CONTROL_CONTEXT = 0x44, CONTROL_TYPE = 0x74, TYPE_MOVIE = 2, CONTROL_OUTCOME = 0x430, OUTCOME_CONTRAST = 4,
    /* a drive request, of phase detection and of a burst */
    REQUEST_TARGET = 0, REQUEST_DIRECTION = 2,
    PHASE_IRIS = 8, PHASE_PROFILE = 0xa, PHASE_MOVES = 0x23,
    BURST_MOVES = 8, BURST_IRIS = 0x57, BURST_PROFILE = 0x58,   /* the last two: of the burst's state */
};

struct lens { int profile, iris; unsigned int context, direction; };
struct window { int farthest, nearest; };

extern const volatile unsigned char ui_mode, movie_drive, input_focus_mode;
extern const volatile unsigned int lens_reference_context;
extern const volatile unsigned short lens_distance_scalars[LAST_DISTANCE + 1];
extern const volatile unsigned char af_search[], af_phase_control[], af_burst[];
extern unsigned int cfgstore_get8_wrapper(unsigned int key);
extern int lens_table_value_to_position(unsigned int value, int profile, int iris,
    unsigned int context, unsigned int direction, unsigned int option);
extern int af_lens_position(void);
extern int af_search_limits(short *farthest, short *nearest);
extern int af_search_start(void *options, void *results);
extern int af_search_step(unsigned char *results, const unsigned char *plan);
extern int af_phase_start(unsigned int context);
extern int af_phase_drive(void *done, void *stopped, void *failed, unsigned char *request);
extern int af_burst_drive(void *done, unsigned char *request);

extern const char af_search_limits_start_call[], af_search_limits_refresh_call[], af_search_start_call[],
    af_search_step_call[], af_phase_start_call[], af_phase_drive_call[], af_burst_drive_call[],
    af_burst_last_drive_call[];

static const struct FM_FocusTravel *volatile current;

/* The press under way. */
static struct {
    int origin;                 /* where the lens was, canonical */
    bool from_phase;            /* phase detection came first */
    bool held;                  /* already reported */
} press;

void FM_Focus_setTravel(const struct FM_FocusTravel *travel)
{
    current = travel;
}

static int half(const volatile unsigned char *state, unsigned int offset)
{
    return *(const volatile short *)(state + offset);
}

static bool stills(void)
{
    return ui_mode == UI_REC && movie_drive != DRIVE_MOVIE && input_focus_mode != FOCUS_MANUAL;
}

static bool single(void)
{
    return stills() && input_focus_mode >= FOCUS_SINGLE_FIRST && input_focus_mode <= FOCUS_SINGLE_LAST;
}

/* The lens as the contrast search sees it. */
static struct lens searched(void)
{
    return (struct lens){half(af_search, SEARCH_PROFILE), af_search[SEARCH_IRIS],
                         *(const volatile unsigned int *)(af_search + SEARCH_CONTEXT), CANONICAL};
}

/* The position of a distance, or false when the lens does not focus that near
 * or stock has no distances for it. */
static bool place(unsigned int distance, const struct lens *lens, int *position)
{
    const unsigned int nearest = lens_distance_scalars[0];
    int result;
    if (cfgstore_get8_wrapper(DISTANCE_TABLE_OFF) == 1 || !nearest || nearest == INFINITY_DISTANCE ||
        lens_distance_scalars[LAST_DISTANCE] != INFINITY_DISTANCE || distance <= nearest)
        return false;
    result = (short)lens_table_value_to_position(distance, lens->profile, lens->iris, lens->context,
                                                 lens->direction, 0);
    if (result <= -0x7fff || result == 0x7fff) return false;    /* stock's marks for no position */
    *position = result;
    return true;
}

/* Moves the ends of a window in to the feature's limits. A limit outside the window
 * leaves it alone, so the two ends never cross. */
static bool narrow(const struct FM_FocusTravel *travel, const struct lens *lens, struct window *window)
{
    const struct window stock = *window;
    unsigned int nearest = 0, farthest = 0;
    int position;
    if (!travel || !travel->limits || !stills()) return false;
    travel->limits(&nearest, &farthest);
    if (nearest && place(nearest, lens, &position) && position > window->farthest && position < window->nearest)
        window->nearest = position;
    if (farthest && place(farthest, lens, &position) && position > window->farthest && position < window->nearest)
        window->farthest = position;
    return window->nearest != stock.nearest || window->farthest != stock.farthest;
}

static void report(const struct FM_FocusTravel *travel)
{
    if (press.held) return;
    press.held = true;
    if (travel->held) travel->held();
}

static void hold(const struct lens *lens, unsigned char *request)
{
    const struct FM_FocusTravel *travel = current;
    struct window window = {-0x8000, 0x7fff};
    short *target = (short *)(request + REQUEST_TARGET);
    int held = *target;
    if (!narrow(travel, lens, &window)) return;
    if (held > window.nearest) held = window.nearest;
    if (held < window.farthest) held = window.farthest;
    if (held == *target) return;
    *target = (short)held;
    report(travel);
}

static void begin(void)
{
    press.origin = af_lens_position();
    press.held = false;
}

static bool search(short *farthest, short *nearest)
{
    const struct lens lens = searched();
    struct window window;
    af_search_limits(farthest, nearest);
    if (af_search[SEARCH_LENS_CLASS] == CLASS_LIMITER) return false;
    window = (struct window){*farthest, *nearest};
    if (!narrow(current, &lens, &window)) return false;
    *farthest = (short)window.farthest;
    *nearest = (short)window.nearest;
    return true;
}

__attribute__((used)) static void searchLimits(short *farthest, short *nearest)
{
    if (search(farthest, nearest)) report(current);
}

/* Stock asks again while the search runs. */
__attribute__((used)) static void searchRefresh(short *farthest, short *nearest)
{
    (void)search(farthest, nearest);
}

__attribute__((used)) static int phaseStart(unsigned int context)
{
    begin();
    press.from_phase = true;
    return af_phase_start(context);
}

/* A search that phase detection asked for belongs to the same press. */
__attribute__((used)) static int searchStart(void *options, void *results)
{
    if (!press.from_phase || af_phase_control[CONTROL_OUTCOME] != OUTCOME_CONTRAST) begin();
    press.from_phase = false;
    return af_search_start(options, results);
}

static void send(const struct FM_FocusTravel *travel, unsigned char *results)
{
    const struct lens lens = searched();
    const int farthest = half(af_search, SEARCH_FAR_STOP), nearest = half(af_search, SEARCH_NEAR_STOP);
    unsigned int distance = 0;
    int target = press.origin;
    switch (travel->missed(&distance)) {
    case FM_FOCUS_MISS_BACK:
        break;
    case FM_FOCUS_MISS_DISTANCE:
        if (!place(distance, &lens, &target)) return;
        break;
    default:
        return;
    }
    if (farthest >= nearest) return;
    if (target > nearest) target = nearest;
    if (target < farthest) target = farthest;
    *(short *)(results + RESULT_TARGET) = (short)target;
    results[RESULT_DIRECTION] = CANONICAL;
}

/* Stock marks a result as focused, as missed, or as neither. */
__attribute__((used)) static int searchStep(unsigned char *results, const unsigned char *plan)
{
    const struct FM_FocusTravel *travel = current;
    const int status = af_search_step(results, plan);
    const bool focused = results[RESULT_FOCUSED] != 0, missed = results[RESULT_MISSED] != 0;
    if (!travel || plan[PLAN_STEP] != STEP_ENDED || focused == missed || !single()) return status;
    if (travel->ended) travel->ended(focused);
    if (missed && travel->missed) send(travel, results);
    return status;
}

__attribute__((used)) static int phaseDrive(void *done, void *stopped, void *failed, unsigned char *request)
{
    const struct lens lens = {half(request, PHASE_PROFILE), request[PHASE_IRIS],
                              *(const volatile unsigned int *)(af_phase_control + CONTROL_CONTEXT),
                              request[REQUEST_DIRECTION]};
    if (request[PHASE_MOVES] && af_phase_control[CONTROL_TYPE] != TYPE_MOVIE) hold(&lens, request);
    return af_phase_drive(done, stopped, failed, request);
}

__attribute__((used)) static int burstDrive(void *done, unsigned char *request)
{
    const struct lens lens = {half(af_burst, BURST_PROFILE), af_burst[BURST_IRIS], lens_reference_context,
                              request[REQUEST_DIRECTION]};
    if (request[BURST_MOVES] == 1) hold(&lens, request);
    return af_burst_drive(done, request);
}

/* Some of these stock callers leave the stack four bytes off. */
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_searchLimits, searchLimits)
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_searchRefresh, searchRefresh)
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_searchStart, searchStart)
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_searchStep, searchStep)
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_phaseStart, phaseStart)
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_phaseDrive, phaseDrive)
FM_ALIGNED_CALLBACK(FM_FocusTravelXpp_burstDrive, burstDrive)

FM_HOOK_BL(af_search_limits_start_call, FM_FocusTravelXpp_searchLimits);
FM_HOOK_BL(af_search_limits_refresh_call, FM_FocusTravelXpp_searchRefresh);
FM_HOOK_BL(af_search_start_call, FM_FocusTravelXpp_searchStart);
FM_HOOK_BL(af_search_step_call, FM_FocusTravelXpp_searchStep);
FM_HOOK_BL(af_phase_start_call, FM_FocusTravelXpp_phaseStart);
FM_HOOK_BL(af_phase_drive_call, FM_FocusTravelXpp_phaseDrive);
FM_HOOK_BL(af_burst_drive_call, FM_FocusTravelXpp_burstDrive);
FM_HOOK_BL(af_burst_last_drive_call, FM_FocusTravelXpp_burstDrive);
