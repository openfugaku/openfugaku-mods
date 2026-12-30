/* INTERVAL TIMER SHOOTING, after the X100VI 1.31 (labels, menu positions,
 * modes) and the X-T4 2.12 (smoothing): infinity for NUMBER OF TIMES, INTERVAL
 * PRIORITY MODE, which keeps P and A exposures within the interval, and
 * EXPOSURE SMOOTHING, which evens out the brightness from frame to frame.
 * NOTES.md has the evidence. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_exposure_interval.h"
#include "fm_features.h"
#include "fm_interval_endless.h"
#include "fm_json.h"
#include "fm_menu_declare.h"
#include "x70_json.h"
#include "x70_settings.h"

FM_FEATURE("INTERVAL TIMER SHOOTING");

/* Percent of the current frame. The X-T4 reads the frame count and weight from
 * per-camera flash data (params 0x6aa9, 0x6aaa), in no update: an inferred
 * value, to tune with a camera timelapse. */
enum { SMOOTHING_WEIGHT = 50 };

volatile int FM_intervalTimer_smoothing;
volatile int FM_intervalTimer_priority;

static void set_exposure(void)
{
    const int shown = !FM_FEATURE_HIDDEN();
    const struct FM_ExposureInterval setting = {
        .smoothing_weight = shown && FM_intervalTimer_smoothing ? SMOOTHING_WEIGHT : 0,
        .within_interval = shown && FM_intervalTimer_priority,
    };
    FM_Exposure_interval(&setting);
}

static void features_changed(void)
{
    FM_CaptureSequence_intervalEndless(!FM_FEATURE_HIDDEN());
    set_exposure();
}
FM_ON(FM_FeaturesChanged, features_changed);

/* ---- Settings ---------------------------------------------------------- */

static const char *const on_off_names[2] = {"off", "on"};

/* OFF, the X100VI default, is omitted. */
#if defined(XPP_TARGET)
/* X-Processor Pro saves each value in a section of its own. */
static int decode_one(const char *text, int length, const char *name, volatile int *value)
{
    jsmntok_t tokens[3];
    struct x70_json json;
    int chosen = 0, found;
    if (x70_json_parse(&json, text, length, tokens, 3) || tokens[0].type != JSMN_OBJECT)
        return -22;
    found = x70_json_enum(&json, name, on_off_names, 2, &chosen);
    if (found < 0 || found != tokens[0].size) return -22;
    *value = chosen;
    set_exposure();
    return 1;
}

static int decode_priority(const char *text, int length)
{
    return decode_one(text, length, "priority", &FM_intervalTimer_priority);
}
static int encode_priority(struct x70_json_writer *w)
{
    if ((unsigned int)FM_intervalTimer_priority > 1) return -1;
    x70_json_text(w, FM_intervalTimer_priority ? "{\"priority\":\"on\"}" : "{}");
    return w->error ? -28 : 0;
}
static char priority_buffer[32];
FM_NATIVE_SETTINGS_SECTION(interval_priority_settings, WHEN_READY, "interval_priority",
                           decode_priority, encode_priority, priority_buffer, sizeof priority_buffer, 0);

static int decode_smoothing(const char *text, int length)
{
    return decode_one(text, length, "smoothing", &FM_intervalTimer_smoothing);
}
static int encode_smoothing(struct x70_json_writer *w)
{
    if ((unsigned int)FM_intervalTimer_smoothing > 1) return -1;
    x70_json_text(w, FM_intervalTimer_smoothing ? "{\"smoothing\":\"on\"}" : "{}");
    return w->error ? -28 : 0;
}
static char smoothing_buffer[32];
FM_NATIVE_SETTINGS_SECTION(interval_smoothing_settings, WHEN_READY, "interval_smoothing",
                           decode_smoothing, encode_smoothing, smoothing_buffer, sizeof smoothing_buffer, 0);
#define PRIORITY_SETTINGS interval_priority_settings
#define SMOOTHING_SETTINGS interval_smoothing_settings
#else
static int decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    int smoothing = 0, priority = 0, found, more;
    if (x70_json_parse(&json, text, length, tokens, 5) || tokens[0].type != JSMN_OBJECT)
        return -22;
    found = x70_json_enum(&json, "smoothing", on_off_names, 2, &smoothing);
    more = x70_json_enum(&json, "priority", on_off_names, 2, &priority);
    if (found < 0 || more < 0 || found + more != tokens[0].size) return -22;
    FM_intervalTimer_smoothing = smoothing;
    FM_intervalTimer_priority = priority;
    set_exposure();
    return 1;
}

static int encode(struct x70_json_writer *w)
{
    int smoothing = FM_intervalTimer_smoothing, priority = FM_intervalTimer_priority;
    if ((unsigned int)smoothing > 1 || (unsigned int)priority > 1) return -1;
    x70_json_text(w, priority && smoothing ? "{\"priority\":\"on\",\"smoothing\":\"on\"}" :
                     priority ? "{\"priority\":\"on\"}" :
                     smoothing ? "{\"smoothing\":\"on\"}" : "{}");
    return w->error ? -28 : 0;
}
static char settings_buffer[32];
FM_NATIVE_SETTINGS_SECTION(interval_timer_settings, WHEN_READY, "interval_timer",
                           decode, encode, settings_buffer, sizeof settings_buffer, 0);
#define PRIORITY_SETTINGS interval_timer_settings
#define SMOOTHING_SETTINGS interval_timer_settings
#endif

/* ---- Menu: after INTERVAL TIMER SHOOTING, as on the X100VI -------------- */

static void changed(uint32_t item, int value)
{
    (void)item;
    (void)value;
    set_exposure();
}

static enum FM_MenuStatus shown_where(bool supported)
{
    return FM_FEATURE_HIDDEN() || !supported ? FM_MenuStatus_HIDDEN : FM_MenuStatus_ENABLED;
}
enum FM_MenuStatus IntervalTimer_priorityStatus(void) { return shown_where(FM_Exposure_intervalLimitSupported()); }
enum FM_MenuStatus IntervalTimer_smoothingStatus(void) { return shown_where(FM_Exposure_intervalSmoothingSupported()); }

#if defined(A7_CARD_TARGET)
/* The row's label box holds about 30 characters. */
#define SMOOTHING_LABEL "INTERVAL TIMER EXP SMOOTHING"
#else
#define SMOOTHING_LABEL "INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING"
#endif

static const struct FM_ActionChoiceDeclaration on_off_choices[] = {{"ON", 1, 0, "on"}, {"OFF", 0, 0, "off"}};
FM_ACTION(interval_priority, .label = "INTERVAL PRIORITY MODE",
          .value = &FM_intervalTimer_priority, FM_CHOICES(on_off_choices), .changed = changed,
          .settings = &PRIORITY_SETTINGS);
FM_ACTION(interval_smoothing, .label = SMOOTHING_LABEL,
          .value = &FM_intervalTimer_smoothing, FM_CHOICES(on_off_choices), .changed = changed,
          .settings = &SMOOTHING_SETTINGS);
FM_MENU(interval_priority, VALUE(interval_priority, STATUS(IntervalTimer_priorityStatus)));
FM_MENU_ATTACH(interval_priority, OPTIONAL(AFTER(shooting.interval_timer_shooting)));
FM_MENU(interval_smoothing, VALUE(interval_smoothing, STATUS(IntervalTimer_smoothingStatus)));
FM_MENU_ATTACH(interval_smoothing, OPTIONAL(AFTER(shooting.interval_timer_shooting)));
/* Where the camera has its own smoothing row, INTERVAL PRIORITY MODE follows that. */
FM_MENU(interval_priority_last, VALUE(interval_priority, STATUS(IntervalTimer_priorityStatus)));
FM_MENU_ATTACH(interval_priority_last, OPTIONAL(AFTER(shooting.interval_timer_exposure_smoothing)));
