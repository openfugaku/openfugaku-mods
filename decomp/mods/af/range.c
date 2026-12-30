/* AF RANGE and AF MISS rows (SHOOTING MENU > AF/MF SETTING, after the stock
 * rows).
 *
 * AF RANGE (FULL / 0.3 M-INF / 1 M-INF) narrows the near end of the lens
 * travel the S1 autofocus uses: the contrast scan plan is clamped by
 * af_scan_limit_plan (pd_far.c) and phase-detection drives are held at the
 * same limit (af_range_decision). Extend-on-fail: only the first scan plan of
 * a press is clamped; if stock builds another plan after a miss in the same
 * press it is left at the full range.
 * AF MISS (HOLD / HYPERFOCAL) makes a missed focus park the lens at the
 * hyperfocal distance for the current aperture (fallback.c, fallback target 2).
 * FULL + HOLD changes nothing: no state, tick or hook does work. The rows only
 * store two integers; the AF hooks test them. */
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_json.h"
#include "x70_json.h"
#include "af.h"
#include "fm_focus_af.h"
#include "fm_hyperfocal_x70.h"

FM_NATIVE_SETTINGS_SHARED struct af_menu_state af_menu;
FM_NATIVE_SETTINGS_SHARED struct af_range_counters af_range_log;
FM_NATIVE_SETTINGS_SHARED int af_range_status;
static char buffer[128];
static int decoded;

int af_range_near_limit(void)
{
    if (af_menu.range && !af_capture_held)
        return af_menu.range == 1 ? AF_RANGE_NEAR_03M : AF_RANGE_NEAR_1M;
    return af_effective.scan_near_limit_pulses;
}
int af_scan_limit_on(void)
{
    return af_effective.scan_limit || (af_menu.range && !af_capture_held);
}
int af_fallback_on(void)
{
    return af_effective.failure_fallback || (af_menu.miss && !af_capture_held);
}
/* A new press: the first scan plan may be clamped again. */
void af_range_press_begin(void)
{
    af_range_log.plans = 0;
}
/* Called by af_scan_limit_plan: 1 when this plan keeps the full range. */
int af_range_extend_plan(void)
{
    if (!af_menu.range || af_capture_held) return 0;
    if (af_range_log.plans++ == 0) return 0;
    ++af_range_log.extended;
    return 1;
}
/* Phase-detection drives never go nearer than the range limit. */
void af_range_decision(void)
{
    int limit = af_range_near_limit();
    struct FM_FocusAfMeasurement m;
    FM_FocusAf_measurement(&m);
    if (m.outcome != FM_FOCUS_AF_MEASURE_AGAIN && m.outcome != FM_FOCUS_AF_FINAL_DRIVE) return;
    /* Nearer than the limit already: stock decides. */
    if (m.drive_target <= limit || m.position > limit) return;
    FM_FocusAf_setDriveTarget(limit);
    ++af_range_log.clamped;
}

/* Hyperfocal distance for the displayed aperture, pulses (lib/hyperfocal,
 * c = 20 um as snap-focus's default). */
int af_miss_hyperfocal_pulses(void)
{
    return FM_hyperfocalPulses(20);
}

static const char *const fields[] = {"range", "miss"};
static int decode(const char *text, int length)
{
    struct x70_json json;
    jsmntok_t tokens[8];
    int values[2] = {0, 0}, i, token, empty;
    if (x70_json_parse(&json, text, length, tokens, 8) < 0 ||
        tokens[0].type != JSMN_OBJECT) return -22;
    empty = tokens[0].size == 0;
    if (!empty && tokens[0].size != 2) return -22;
    for (i = 0; !empty && i < 2; ++i) {
        token = x70_json_find(&json, 0, fields[i]);
        if (token < 0 || x70_json_integer(&json, token, &values[i]) < 0 ||
            values[i] < 0 || values[i] > (i ? 1 : 2)) return -22;
    }
    if (decoded && values[0] == af_menu.range && values[1] == af_menu.miss) return 0;
    decoded = 1;
    af_menu.range = values[0];
    af_menu.miss = values[1];
    return 1;
}
static int encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"range\":");
    x70_json_int(writer, af_menu.range);
    x70_json_text(writer, ",\"miss\":");
    x70_json_int(writer, af_menu.miss);
    x70_json_text(writer, "}");
    return writer->error ? -22 : 0;
}
FM_NATIVE_SETTINGS_SHARED struct x70_settings_file af_range_settings =
    X70_SETTINGS_SECTION("af_range", decode, encode, buffer, sizeof buffer, 0);

static const struct FM_ActionChoiceDeclaration range_choices[] = {
    {"FULL", 0}, {"0.3 M - INF", 1}, {"1 M - INF", 2}
};
FM_ACTION(af_range, .label = "AF RANGE", .value = &af_menu.range,
          FM_CHOICES(range_choices), .settings = &af_range_settings);
FM_MENU(af_range, VALUE(af_range));
FM_MENU_ATTACH(af_range, IN(af_mf), ORDER(10));

static const struct FM_ActionChoiceDeclaration miss_choices[] = {
    {"HOLD", 0}, {"HYPERFOCAL", 1}
};
FM_ACTION(af_miss, .label = "AF MISS", .value = &af_menu.miss,
          FM_CHOICES(miss_choices), .settings = &af_range_settings);
FM_MENU(af_miss, VALUE(af_miss));
FM_MENU_ATTACH(af_miss, IN(af_mf), ORDER(11));
static void range_start(void)
{
    af_range_status = x70_settings_start(&af_range_settings, 300);
}
FM_ON(FM_BootScreenOn, range_start);
