/* X-T20 2.11, X-S10 3.11 and X-T30 2.01 eye sensor (research cited in eye-sensor-delay's
 * README): the eye task polls the proximity sensor and publishes the approach
 * key (0x2b and 0x2c) and the departure key (0x82b and 0x82c) itself, so the hold sits at its two publish calls
 * and its two poll calls. */
#include "x70mod.h"
#include "fm_hook.h"
#include "fm_work.h"
#include "x70_timer_clock.h"
#include "../../../../include/fm_input_eye.h"

extern unsigned int dispatch_current_task(void);
extern int service_queue_send(unsigned int queue, const void *message);
extern void eye_sensor_poll(void);
extern void eye_sensor_publish_key(unsigned int key);
extern int eye_sensor_read_register(unsigned int reg, unsigned int size, void *out);
extern const volatile unsigned short eye_sensor_away_threshold;
extern char eye_sensor_departure_call[], eye_sensor_approach_call[];
extern char eye_sensor_event_scan_call[], eye_sensor_timeout_scan_call[];

/* The eye task's queue and its poll command are target facts (target
 * "defines"); the defaults are the X-T20 2.11's. */
#ifndef FM_EYE_SENSOR_QUEUE
#define FM_EYE_SENSOR_QUEUE 0x34
#endif
#ifndef FM_EYE_SENSOR_SCAN
#define FM_EYE_SENSOR_SCAN 0x143e
#endif

enum { EYE_QUEUE = FM_EYE_SENSOR_QUEUE, EYE_SCAN = FM_EYE_SENSOR_SCAN, PROXIMITY_DATA = 0x18 };

/* The eye task owns the pending key and its deadline. Stock still configures
 * the sensor's near/far thresholds immediately, including while a key waits. */
static FM_InputEyeDelay delay_query;
static unsigned int held_key, deadline;

/* The work only requests a scan on the stock eye task. EYE_SCAN runs the
 * poll even when the active-low interrupt pin is high after acknowledging
 * the original approach. The deadline rejects a scan from an earlier hold. */
static void request_scan(void)
{
    const struct {
        unsigned short command;
        unsigned char source, queue;
        unsigned int length;
        const void *payload;
    } message = {EYE_SCAN, dispatch_current_task(), EYE_QUEUE, 0, 0};
    (void)service_queue_send(EYE_QUEUE, &message);
}
FM_WORK_DEFINE(scan_work, request_scan, FM_PHASE_MAIN);

__attribute__((used)) static void hold_approach(unsigned int key)
{
    unsigned int delay = delay_query ? delay_query() : 0;
    if (delay) {
        deadline = FM_TimerClock_milliseconds() + delay;
        if (FM_Work_scheduleAfter(&scan_work, delay) >= 0) {
            held_key = key;
            return;
        }
    }
    eye_sensor_publish_key(key);
}

__attribute__((used)) static void send_departure(unsigned int key)
{
    if (held_key) {
        held_key = 0;
        FM_Work_cancel(&scan_work);
        return;
    }
    eye_sensor_publish_key(key);
}

__attribute__((used)) static void finish_scan(void)
{
    unsigned short proximity;
    eye_sensor_poll();
    if (!held_key || (int)(FM_TimerClock_milliseconds() - deadline) < 0) return;
    /* A timer-driven scan can find no latched interrupt. Confirm the eye is
     * still within stock's near-state threshold before publishing the key. */
    if (eye_sensor_read_register(PROXIMITY_DATA, sizeof proximity, &proximity) ||
        proximity <= eye_sensor_away_threshold) return;
    unsigned int key = held_key;
    held_key = 0;
    eye_sensor_publish_key(key);
}

FM_ALIGNED_CALLBACK(FM_InputEye_departure, send_departure)
FM_ALIGNED_CALLBACK(FM_InputEye_approach, hold_approach)
FM_ALIGNED_CALLBACK(FM_InputEye_scan, finish_scan)
/* Each site the target names is a stock A32 BL; the build checks that before
 * it retargets the call. */
FM_HOOK_BL((unsigned int)eye_sensor_departure_call, FM_InputEye_departure);
FM_HOOK_BL((unsigned int)eye_sensor_approach_call, FM_InputEye_approach);
FM_HOOK_BL((unsigned int)eye_sensor_event_scan_call, FM_InputEye_scan);
FM_HOOK_BL((unsigned int)eye_sensor_timeout_scan_call, FM_InputEye_scan);

void FM_Input_eyeHold(FM_InputEyeDelay milliseconds) { delay_query = milliseconds; }
