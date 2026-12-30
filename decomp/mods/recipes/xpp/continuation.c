/* Schedule catalog work outside the storage callback. The catalog retains
 * its periodic media sampling and bounded parse/capture gates. */
#include "continuation.h"
#include "fm_cardio_events.h"
#include "fm_work.h"

FM_WORK_DEFINE(FM_recipesContinuation, FM_Recipes_continue, FM_PHASE_OVERLAYS);

static void FM_recipesCompleted(const struct FM_CardJobCompleted *event)
{
    if(FM_Recipes_ownsJob(event->job))
        (void)FM_Work_schedule(&FM_recipesContinuation);
}
FM_ON(FM_CardJobCompleted, FM_recipesCompleted);
