#include "fm_critical_sections.h"
#include "../../include/target/fm_settings_schedule.h"
#include "../../include/target/fm_settings_state.h"
#include "../../include/fm_settings_flush.h"
#include "window.h"

/* Settings runs for which one flush call keeps the gate open. */
#define WINDOW_RUNS 20

static unsigned int failed_saves(void)
{
    unsigned int sum = 0;
    for (int i = 0; i < x70_settings_runtime.count; i++)
        sum += *(const volatile unsigned int *)&x70_settings_runtime.files[i]->failed;
    return sum;
}

void FM_NativeSettingsEndFlush(void) { FM_SettingsXp5_openWindow(0, 0); }

int FM_NativeSettingsFlush(enum FM_SettingsFlushReason reason)
{
    static int flushing;
    static unsigned int failed_before;
    if (FM_NativeSettingsSavePending()) {
        if (!flushing) {
            flushing = 1;
            failed_before = failed_saves();
        }
        FM_SettingsXp5_openWindow(WINDOW_RUNS, reason == FM_SETTINGS_FLUSH_POWER_OFF);
        (void)x70_settings_schedule();
        return 1;
    }
    FM_NativeSettingsEndFlush();
    if (!flushing) return 0;
    flushing = 0;
    return failed_saves() == failed_before ? 0 : -5;
}
