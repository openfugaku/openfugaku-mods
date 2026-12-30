#include "api.h"
#include "x70mod.h"
#include "x70_battery_meter.h"
#include "drivers/power/battery_state.h"
#include "fm_battery_sample.h"

struct FM_BatterySample FM_Battery_sample(void)
{
    int level;
    unsigned short adc = battery_state.measurement;
    return (struct FM_BatterySample){adc, battery_get_level(&level) ? 255 : level};
}

enum { SMOOTH_MS = 4000, PUSH_MS = 10000, KNOWN_MS = 60000, AC = 7 };

static float sample(void) { return (float)battery_state.measurement; }

void x70_battery_meter_start(struct x70_battery_meter *m, unsigned int now_ms)
{
    m->smoothed = m->idle = sample();
    m->count = m->next = 0;
    m->last_ms = now_ms;
    m->pushed_ms = now_ms - PUSH_MS;
    x70_battery_meter_update(m, now_ms);
}

void x70_battery_meter_update(struct x70_battery_meter *m, unsigned int now_ms)
{
    unsigned int elapsed = now_ms - m->last_ms;
    if (elapsed > SMOOTH_MS) elapsed = SMOOTH_MS;
    m->smoothed += (sample() - m->smoothed) * (float)elapsed * (1.0f / SMOOTH_MS);
    m->last_ms = now_ms;
    if (now_ms - m->pushed_ms < PUSH_MS) return;
    m->history[m->next] = m->smoothed;
    m->history_ms[m->next] = now_ms;
    m->next = m->next + 1 == X70_BATTERY_METER_HISTORY ? 0 : m->next + 1;
    if (m->count < X70_BATTERY_METER_HISTORY) m->count++;
    m->pushed_ms = now_ms;
}

static int rounded(float v) { return (int)(v >= 0 ? v + 0.5f : v - 0.5f); }

void x70_battery_meter_read(const struct x70_battery_meter *m, struct x70_battery_reading *out)
{
    unsigned int oldest, newest, span;
    int level = 0;
    float per_minute, end = (float)battery_thresholds[3].level;
    out->counts = rounded(m->smoothed);
    out->sag = rounded(m->idle - m->smoothed);
    out->external = !battery_get_level(&level) && level == AC;
    out->known = 0;
    out->drain_tenths = 0;
    out->minutes_left = -1;
    if (m->count < 2) return;
    newest = m->next ? m->next - 1 : X70_BATTERY_METER_HISTORY - 1;
    oldest = m->count < X70_BATTERY_METER_HISTORY ? 0 : m->next;
    span = m->history_ms[newest] - m->history_ms[oldest];
    if (span < KNOWN_MS) return;
    out->known = 1;
    per_minute = (m->history[oldest] - m->history[newest]) * 60000.0f / (float)span;
    out->drain_tenths = rounded(per_minute * 10);
    if (out->drain_tenths > 0)
        out->minutes_left = m->smoothed > end ? rounded((m->smoothed - end) / per_minute) : 0;
}
