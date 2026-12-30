#include "fm_event.h"
#include "fm_log.h"
#include "fm_cardio.h"
#include "x70mod.h"
X70_SHARED struct FM_CardioJob log_fixture_job;
unsigned int log_fixture_active, log_fixture_nested;
static int inner(void)
{
    unsigned int i;
    unsigned int contexts=FM_Log_capabilities()->contexts;
    for (i=0;i<contexts;++i)
        if (FM_Log_activeSlot(FM_Log_state,i) && FM_Log_activeSlot(FM_Log_state,i)->kind == Callback_Query && FM_Log_activeSlot(FM_Log_state,i)->previous)
            log_fixture_nested = 1;
    return -17;
}
static int outer(void)
{
    unsigned int i;
    unsigned int contexts=FM_Log_capabilities()->contexts;
    for (i=0;i<contexts;++i)
        if (FM_Log_activeSlot(FM_Log_state,i) && FM_Log_activeSlot(FM_Log_state,i)->kind == Callback_Activate) log_fixture_active = 1;
    return FM_LOG_INT(0, inner, Callback_Query, 0, 0, inner());
}
int log_fixture_call(void)
{
    return FM_LOG_INT(0, outer, Callback_Activate, 9, 1, outer());
}
#include "x70mod.h"
X70_SHARED void *volatile log_fixture_exports[] = {
    &log_fixture_job, (void *)log_fixture_call, (void *)FM_Log_copy,
    (void *)FM_Cardio_write, (void *)FM_Cardio_read,
};
static void initialize(void) { (void)log_fixture_exports[0]; }
FM_ON(FM_BootSettings, initialize);
