#include "fm_log.h"

int log_aarch64_fixture_start(unsigned int ticks, const void *services)
{
    (void)services;
    (void)FM_Log_write(Log_Text, 1, ticks, 0, 0, 0);
    return 0;
}
