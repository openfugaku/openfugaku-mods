/* SOFTWARE ND as a drive mode in BKT SELECT and DRIVE DIAL: the camera takes the
 * frames of one press itself (fm_burst_average.h), each at the shortened speed.
 * A body
 * without such drive modes takes control.c with the files it leads to. */
#include "fm_drive_mode_records.h"
#if defined(FM_DRIVE_MODE_RECORDS)
#include "fm_event.h"
#include "fm_features.h"
#include "fm_work.h"
#include "fm_exposure_shutter.h"
#include "fm_burst_average.h"
#include "fm_bkt_modes.h"
#include "fm_shooting_text.h"
#include "exposure.h"
#include "strength.h"
#include "control.h"

volatile unsigned int software_nd_strength = SOFTWARE_ND_AUTO;
volatile unsigned int software_nd_auto_stops;    /* AUTO's present choice */
static volatile int entered;
static volatile unsigned int touched;
static volatile int planned_step;           /* the set speed of the burst on its way */

/* --- The choice ------------------------------------------------------------ */
unsigned int software_nd_saved_strength(void) { return software_nd_strength; }
unsigned int software_nd_choice(void) { return software_nd_strength + 1; }
int software_nd_touched(void) { return touched != 0; }
int software_nd_load(unsigned int saved, int selected)
{
    (void)selected;                         /* the dial and BKT SELECT keep that */
    software_nd_strength = saved;
    return 0;
}
int software_nd_choose(unsigned int choice)
{
    if (!choice || choice >= SOFTWARE_ND_CHOICES) return -22;
    software_nd_strength = choice - 1;
    touched = 1;
    software_nd_settings_changed();
    return 0;
}

static int wanted(void) { return entered && !FM_FEATURE_HIDDEN(); }
static void enter(void) { entered = 1; FM_BurstAverage_changed(); }
static void leave(void)
{
    FM_BurstAverage_cancel();
    entered = 0;
    FM_BurstAverage_changed();
}
static void offer(void) { (void)FM_BktMode_registerContinuous("software_nd", enter, leave); }
FM_ON(FM_BktModesCollect, offer);

/* --- The exposure ---------------------------------------------------------- */
static int plan_at(int step, unsigned int stops, struct software_nd_exposure *exposure, struct FM_BurstPlan *burst)
{
    int status = software_nd_expose(step, stops, 1, exposure);
    if (status) return status;
    burst->window_ms = software_nd_tv_ms(FM_Exposure_shutterTv(step, 1));
    burst->exposure_ms = software_nd_tv_ms(exposure->actual_tv);
    return FM_BurstAverage_canTake(burst) ? 0 : SOFTWARE_ND_PLAN_EXPOSURE;
}

/* Bit n: the camera can take the set speed with n stops of ND. Bit 0 with any
 * other: AUTO may need none. Kept with its step in one word. */
static unsigned int available(int step)
{
    static volatile unsigned int kept;
    struct software_nd_exposure exposure;
    struct FM_BurstPlan burst;
    unsigned int known = kept, mask = 0, stops;
    if (known >> 24 == (unsigned int)step) return known & 0xffffffu;
    for (stops = 1; stops < SOFTWARE_ND_CANDIDATES; ++stops)
        if (!plan_at(step, stops, &exposure, &burst)) mask |= 1u << stops;
    if (mask) mask |= 1;
    kept = (unsigned int)step << 24 | mask;
    return mask;
}

static unsigned int stops_now(void) { return software_nd_strength == SOFTWARE_ND_AUTO ? software_nd_auto_stops : software_nd_strength; }

static int taken(const struct FM_ExposureMeter *meter)
{
    struct software_nd_exposure exposure;
    struct FM_ExposureScene scene;
    int fixed = FM_BurstAverage_isPlanned(), step;
    unsigned int mask, stops;
    if (!wanted()) return 0;
    step = fixed ? planned_step : FM_Exposure_shutterStep();
    if (!step) return 0;
    mask = available(step);
    if (software_nd_strength == SOFTWARE_ND_AUTO && !fixed && !FM_Exposure_scene(meter, &scene)) {
        /* In S the lens can close to its smallest aperture before ND has to
         * help; in M the aperture is given. */
        int excess = scene.brightness + scene.sensitivity - FM_Exposure_shutterTv(step, 1) -
            (scene.manual ? scene.aperture : scene.smallest_aperture + scene.compensation);
        software_nd_auto_stops = software_nd_choose_metered(excess, mask, scene.manual, software_nd_auto_stops);
    }
    stops = stops_now();
    if (!stops || !(mask >> stops & 1) || software_nd_expose(step, stops, 1, &exposure)) return 0;
    return exposure.step;
}

static int plan(struct FM_BurstPlan *burst)
{
    struct software_nd_exposure exposure;
    int step = FM_Exposure_shutterStep();
    unsigned int stops = stops_now();
    planned_step = step;
    if (!step || !(available(step) >> stops & 1)) return SOFTWARE_ND_PLAN_EXPOSURE;
    (void)plan_at(step, stops, &exposure, burst);       /* AUTO without ND is one frame */
    return 0;
}

/* --- Why a press took nothing ----------------------------------------------- */
enum { SHOWN_MS = 2500 };
static const char *volatile shown;              /* a constant below, or 0 */
static void hide(void) { shown = 0; }
FM_WORK_DEFINE(hide_work, hide, FM_PHASE_OVERLAYS);

static void refused(void)
{
    static const char *const too_fast[] = {
        "SHUTTER TOO FAST FOR ND", "SHUTTER TOO FAST FOR ND2", "SHUTTER TOO FAST FOR ND4",
        "SHUTTER TOO FAST FOR ND8", "SHUTTER TOO FAST FOR ND16"};
    shown = FM_Exposure_shutterStep() ? too_fast[software_nd_strength] : "ND: SET A SHUTTER SPEED";
    (void)FM_Work_scheduleAfter(&hide_work, SHOWN_MS);
}

/* Stock draws the shooting display several times a second, so the line comes
 * and goes without a redraw request. */
static void draw(void)
{
    const char *text = shown;
    if (text && wanted() && FM_ShootingText_visible()) FM_ShootingText_line(FM_SHOOTING_TEXT_TITLE, text);
}

static const struct FM_BurstAverage burst_average = {wanted, plan, refused};
static void start(void)
{
    FM_BurstAverage_use(&burst_average);
    FM_Exposure_takeShutter(taken);
    (void)FM_ShootingText_register(draw);
}
FM_ON(FM_BootSettings, start);
#endif
