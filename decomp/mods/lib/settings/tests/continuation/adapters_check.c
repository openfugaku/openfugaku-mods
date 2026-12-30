/* Exercise the exact event handlers; the fake scheduler owns deferred time. */
#include <assert.h>
#include "../../camera/continuation/continuation.c"
#include "../../../../recipes/xpp/continuation.c"

static struct FM_CardioJob settings_job,recipes_job,unrelated_job;
static const FM_Work *pending[2];
static unsigned int settings_runs,recipes_runs,enqueued;
static int in_emitter,complete_during_work;
static void emit(struct FM_CardioJob *job);

int FM_NativeSettingsOwnsJob(const struct FM_CardioJob *job)
{ return job==&settings_job; }
int FM_Recipes_ownsJob(const struct FM_CardioJob *job)
{ return job==&recipes_job; }
void FM_NativeSettingsContinue(void)
{
    assert(!in_emitter);++settings_runs;
    if(complete_during_work){
        complete_during_work=0;
        emit(&settings_job);emit(&settings_job);
    }
}
void FM_Recipes_continue(void)
{ assert(!in_emitter);++recipes_runs; }
int FM_Work_schedule(const FM_Work *work)
{
    assert(in_emitter);
    unsigned int at=work->run==FM_NativeSettingsContinue?0:1;
    assert(work->run==FM_NativeSettingsContinue||work->run==FM_Recipes_continue);
    assert(work->phase==(at?FM_PHASE_OVERLAYS:FM_PHASE_MAIN));
    if(pending[at]){assert(pending[at]==work);return 0;}
    pending[at]=work;++enqueued;return 1;
}
static void emit(struct FM_CardioJob *job)
{
    const struct FM_CardJobCompleted event={.job=job,.state=FM_CARDIO_DONE};
    in_emitter=1;
    FM_settingsCompleted(&event);
    FM_recipesCompleted(&event);
    in_emitter=0;
}
static void run(void)
{
    for(unsigned int i=0;i<2;++i){
        const FM_Work *work=pending[i];
        pending[i]=0;
        if(work)work->run();
    }
}
int main(void)
{
    emit(0);emit(&unrelated_job);
    assert(!enqueued&&!settings_runs&&!recipes_runs);
    for(unsigned int i=0;i<100;++i){emit(&settings_job);emit(&recipes_job);}
    assert(enqueued==2&&!settings_runs&&!recipes_runs);
    run();
    assert(settings_runs==1&&recipes_runs==1);
    emit(&recipes_job);run();
    assert(settings_runs==1&&recipes_runs==2&&enqueued==3);
    /* A worker can finish the next native job before this owner pass has
     * returned. Its notification queues one later pass, never reentry. */
    complete_during_work=1;emit(&settings_job);run();
    assert(settings_runs==2&&pending[0]&&enqueued==5);
    run();assert(settings_runs==3&&!pending[0]&&enqueued==5);
    return 0;
}
