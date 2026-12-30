#include "fixture.h"
#include "work_fixture.h"

static struct {
    struct FM_Settings *settings;
    unsigned int retries;
    bool pending, paused;
} work;

static FM_SettingsMedium medium(void *context)
{
    (void)context;
    return FM_CardioTestMedium();
}

static void schedule(void *context)
{
    (void)context;
    work.pending = true;
}

static bool retry_read(void *context)
{
    (void)context;
    if (!work.retries)
        return false;
    --work.retries;
    return true;
}

void FM_WorkTestStart(struct FM_Settings *settings)
{
    static const struct FM_SettingsWork provider = {medium, schedule, retry_read};
    work.settings = settings;
    work.retries = 0;
    work.pending = work.paused = false;
    settings->work = &provider;
    settings->work_context = NULL;
}

bool FM_WorkTestStep(void)
{
    if (!work.pending || work.paused)
        return false;
    work.pending = false;
    FM_SettingsRun(work.settings);
    return true;
}

void FM_WorkTestPause(bool paused)
{
    work.paused = paused;
}

void FM_WorkTestRetries(unsigned int count)
{
    work.retries = count;
}
