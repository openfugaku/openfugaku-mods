/* Selected by target wiring where the shared work scheduler is qualified. */
#include "../../include/target/fm_settings_schedule.h"
#include "fm_cardio_events.h"
#include "fm_work.h"

FM_WORK_DEFINE(FM_settingsContinuation, FM_NativeSettingsContinue, FM_PHASE_MAIN);

static void FM_settingsCompleted(const struct FM_CardJobCompleted *event)
{
    if(FM_NativeSettingsOwnsJob(event->job))
        (void)FM_Work_schedule(&FM_settingsContinuation);
}
FM_ON(FM_CardJobCompleted, FM_settingsCompleted);
