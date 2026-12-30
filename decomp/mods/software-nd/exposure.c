/* The camera's shutter speeds as the planner's table. */
#include "fm_exposure_shutter.h"
#include "exposure.h"

enum { STEPS_MAX = 64 };

/* The values never change, so tasks that fill it at the same time agree. */
static struct software_nd_shutter table[STEPS_MAX];
static unsigned int filled;

static unsigned int fill(void)
{
    int first, last, step;
    unsigned int count = 0;
    FM_Exposure_electronicSteps(&first, &last);
    for (step = first; step <= last && count < STEPS_MAX; ++step, ++count)
        table[count] = (struct software_nd_shutter){step, FM_Exposure_shutterTv(step, 0), FM_Exposure_shutterTv(step, 1)};
    __sync_synchronize();
    return filled = count;
}

int software_nd_expose(int step, unsigned int stops, unsigned int generation, struct software_nd_exposure *output)
{
    unsigned int count = *(volatile unsigned int *)&filled;
    if (!step) step = FM_Exposure_shutterStep();
    if (!step) return SOFTWARE_ND_PLAN_EXPOSURE;
    if (!count) count = fill();
    return software_nd_plan_shutter(table, count, FM_Exposure_shutterTv(step, 1), stops, generation, output);
}
