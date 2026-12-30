/* The distance row, its choices, and SNAP FOCUS as a button action. */
#include "fm_action_declare.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "snap_focus.h"

#if defined(FM_XT20_STOCK_MENU)
#define FEATURE_LABEL "SNAP FOCUS"
#else
#define FEATURE_LABEL "MF SNAP FOCUS"
#endif
FM_FEATURE(FEATURE_LABEL);

#if defined(XP4_TARGET)
#define BUTTON_PLACES FM_ASSIGN_CONTROL
#define DISTANCE_PLACES 0
#elif defined(A7_CARD_TARGET)
#define BUTTON_PLACES FM_ASSIGN_FN | FM_ASSIGN_CONTROL
#define DISTANCE_PLACES FM_ASSIGN_Q
#else
#define BUTTON_PLACES FM_ASSIGN_FN | FM_ASSIGN_CONTROL
#define DISTANCE_PLACES FM_ASSIGN_Q | FM_ASSIGN_FN | FM_ASSIGN_CONTROL
#endif

/* GR III manual plus firmware additions (0.3 m and 3.5 m).
 * Conversion and reachability belong to the body. */
#define DISTANCES(X) X(0.3, "0.3m") X(1, "1m") X(1.5, "1.5m") X(2, "2m") \
    X(2.5, "2.5m") X(3.5, "3.5m") X(5, "5m") X(0, "INF")
#define DISTANCE(meters, text) meters,
static const double distance_meters[] = {DISTANCES(DISTANCE)};
#undef DISTANCE
#define DISTANCE(meters, text) text,
#define HYPERFOCAL_NAME "HYPERFOCAL"
/* Every choice a body can list, and their number, which the build wants as a
 * literal. No X-Processor 4 body lists HYPERFOCAL (FM_FocusPreset_hasHyperfocal). */
#ifdef XP4_TARGET
static const char *const names[] = {"OFF", DISTANCES(DISTANCE)};
#define NAME_COUNT 9
#else
static const char *const names[] = {"OFF", DISTANCES(DISTANCE) HYPERFOCAL_NAME};
#define NAME_COUNT 10
#endif
#undef DISTANCE
enum { DISTANCE_COUNT = sizeof distance_meters / sizeof *distance_meters, HYPERFOCAL = DISTANCE_COUNT + 1 };
_Static_assert(NAME_COUNT == sizeof names / sizeof *names, "Count every choice");

static int count(uint32_t item)
{
    (void)item;
    return NAME_COUNT > HYPERFOCAL && FM_FocusPreset_hasHyperfocal() ? HYPERFOCAL + 1 : HYPERFOCAL;
}

/* The choice in effect; a distance saved by double tap shows as its nearest. */
static int read_choice(uint32_t item)
{
    unsigned int i;
    int best = -1, candidate;
    long long best_difference = 0;
    (void)item;
    if (!READ(snap_enabled)) return 0;
    if (READ(snap_hyperfocal)) return HYPERFOCAL;
    for (i = 0; i < DISTANCE_COUNT; ++i) {
        long long difference;
        if (FM_FocusPreset_distanceToTarget(distance_meters[i], &candidate)) continue;
        difference = (long long)candidate - READ(snap_target);
        if (difference < 0) difference = -difference;
        if (best < 0 || difference < best_difference) {
            best = (int)i;
            best_difference = difference;
        }
    }
    return best < 0 ? -1 : best + 1;
}

static int allowed(int index)
{
    int target;
    if (!index) return 1;
    if (index == HYPERFOCAL) return FM_FocusPreset_hasHyperfocal();
    return index > 0 && index < HYPERFOCAL &&
        !FM_FocusPreset_distanceToTarget(distance_meters[index - 1], &target);
}

static enum FM_Result write_choice(uint32_t item, int index)
{
    int target = 0;
    (void)item;
    if (!allowed(index)) return FM_Result_REJECTED;
    if (index && index != HYPERFOCAL &&
        FM_FocusPreset_distanceToTarget(distance_meters[index - 1], &target)) return FM_Result_REJECTED;
    WRITE(snap_enabled, index ? 1 : 0);
    if (index == HYPERFOCAL) WRITE(snap_hyperfocal, 1);
    else if (index) {
        WRITE(snap_hyperfocal, 0);
        WRITE(snap_target, target);
    }
    snap_recompose();
    FM_NativeSettingsRequestSave(&snap_settings, 0);
    return FM_Result_DONE;
}

/* The listed distance alone cannot give back a distance between two, or the
 * one kept behind OFF and HYPERFOCAL. */
static struct {
    int target;
    unsigned int enabled, hyperfocal;
} kept;

static void keep(uint32_t item)
{
    (void)item;
    kept.target = READ(snap_target);
    kept.enabled = READ(snap_enabled);
    kept.hyperfocal = READ(snap_hyperfocal);
}

static void put_back(uint32_t item)
{
    (void)item;
    WRITE(snap_target, kept.target);
    WRITE(snap_enabled, kept.enabled);
    WRITE(snap_hyperfocal, kept.hyperfocal);
    snap_recompose();
    FM_NativeSettingsRequestSave(&snap_settings, 0);
}

static void copy(struct FM_Text *out, const char *text)
{
    unsigned int i;
    for (i = 0; text[i] && i + 1 < sizeof out->utf8; ++i) out->utf8[i] = text[i];
    out->utf8[i] = 0;
}

static void option(uint32_t item, int index, struct FM_ActionOption *out)
{
    if (index < 0 || index >= count(item)) return;
    out->key = (uint32_t)index;
    out->allowed = allowed(index);
    out->name = names[index];
#ifdef FM_XT20_STOCK_MENU
    /* A quick menu tile breaks a long value at a space: HYPER above FOCAL. */
    copy(&out->caption, index == HYPERFOCAL ? "HYPER FOCAL" : names[index]);
#else
    copy(&out->caption, names[index]);
#endif
}

void SnapFocus_distanceText(struct FM_Text *out)
{
    char text[8];
    const char *label = !READ(snap_enabled) ? names[0] : READ(snap_hyperfocal) ? HYPERFOCAL_NAME :
        snap_target_text(READ(snap_target), text);
    copy(out, label ? label : "");
}

enum FM_MenuStatus SnapFocus_status(void)
{
    return FM_FEATURE_HIDDEN() || !FM_FocusPreset_available() ? FM_MenuStatus_HIDDEN : FM_MenuStatus_ENABLED;
}

FM_ACTION(snap_focus_distance, .label = "MF SNAP FOCUS", .short_label = "SNAP",
          .read = read_choice, .write = write_choice, .count = count, .option = option,
          .option_limit = NAME_COUNT, .option_names = names,
          .checkpoint = keep, .restore = put_back,
          .assign = DISTANCE_PLACES);
FM_MENU(snap_focus_distance, VALUE(snap_focus_distance, TEXT(SnapFocus_distanceText), STATUS(SnapFocus_status)));
FM_MENU_ATTACH(snap_focus_distance, OPTIONAL(AFTER(shooting.mf_assist)), ORDER(420));

/* One activation is a tap; a button tells a tap from a hold and a double tap
 * (snap_focus.c, fm_control_hold.h). */
static void run(uint32_t item)
{
    (void)item;
    snap_trigger_tap();
}
static int enabled(uint32_t item) { (void)item; return !FM_FEATURE_HIDDEN() && FM_FocusPreset_available(); }
FM_ACTION(snap_focus, .label = "SNAP FOCUS", .run = run, .enabled = enabled, .assign = BUTTON_PLACES);
