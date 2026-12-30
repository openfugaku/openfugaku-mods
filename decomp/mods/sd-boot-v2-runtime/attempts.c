#include "attempts.h"

void FM_ReleaseAttempts_run(void)
{
    unsigned int attempt, delay_ms = 1000;
    for (attempt = 1; FM_ReleaseAttempt_waitForSdCard(); ++attempt) {
        const bool last = attempt == FM_RELEASE_ATTEMPTS;
        if (FM_ReleaseAttempt_confirm(last) && FM_ReleaseAttempt_close()) return;
        if (last) return;
        FM_ReleaseAttempt_pause(delay_ms);
        if (delay_ms < 60000) delay_ms = delay_ms > 30000 ? 60000 : delay_ms * 2;
    }
}
