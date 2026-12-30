#ifndef X70_BATTERY_METER_H
#define X70_BATTERY_METER_H

/* Battery drain from the reading stock's battery task stores
 * (battery_state.measurement: raw 10-bit ADC5 counts of battery voltage;
 * FULL to END spans about 88 counts on X70 1.10). This is voltage, not
 * current: it sags under load at once and falls as charge is used.
 * One owner serializes start/update/read; update at any rate. */
#define X70_BATTERY_METER_HISTORY 36u   /* one entry per 10 s: six minutes */
struct x70_battery_meter {
    float smoothed, idle;               /* counts, about 4 s smoothing */
    float history[X70_BATTERY_METER_HISTORY];
    unsigned int history_ms[X70_BATTERY_METER_HISTORY];
    unsigned int count, next, last_ms, pushed_ms;
};
struct x70_battery_reading {
    int counts;          /* smoothed reading */
    int sag;             /* idle reading at start minus now: load since start */
    int drain_tenths;    /* fall in tenths of a count per minute; valid when known */
    int minutes_left;    /* at this rate until stock's END threshold; -1 when not falling */
    int known;           /* a minute of history */
    int external;        /* stock reports external power (AC): no drain to measure */
};
/* Take the current reading as the idle reference. */
void x70_battery_meter_start(struct x70_battery_meter *, unsigned int now_ms);
void x70_battery_meter_update(struct x70_battery_meter *, unsigned int now_ms);
void x70_battery_meter_read(const struct x70_battery_meter *, struct x70_battery_reading *);
#endif
