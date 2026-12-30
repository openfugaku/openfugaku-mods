/* At power off, finish a pending save before stock unmounts the SD card
 * (lib/power). The settings and cardio runs do the writing as usual, so the
 * safe replacement and any job in flight keep their order; the UI task only
 * holds the gate open and sleeps. After the limit, power off continues and an
 * unfinished save is recovered at the next load. */
#include "x70mod.h"
#include "api.h"
#include "fm_critical_sections.h"
#include "../../include/target/fm_settings_platform.h"
#include "../../include/target/fm_settings_state.h"
#include "../../include/fm_settings_flush.h"
#include "fm_power.h"

/* A tick is 10 ms: at most 3 s, seen in the X-S20 emulator. */
#define SLEEP_TICKS 2
#define POLLS 150
#define RUN_PERIOD_MS 10

static void power_off_flush(void)
{
    int period;
    if (!x70_settings_runtime.running || !FM_NativeSettingsSavePending()) return;
    period = x70_settings_runtime.period_ms;
    x70_settings_runtime.period_ms = RUN_PERIOD_MS;
    for (int polls = 0; polls < POLLS && FM_SettingsCard_ready() &&
                        FM_NativeSettingsFlush(FM_SETTINGS_FLUSH_POWER_OFF) > 0; polls++)
        (void)tx_thread_sleep(SLEEP_TICKS);
    FM_NativeSettingsEndFlush();
    x70_settings_runtime.period_ms = period;
}
FM_ON(FM_PowerOffStarting, power_off_flush);
