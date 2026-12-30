#include "x70_native_catalog.h"
#include "fm_event.h"
#include "x70_native_catalog.c.inc"

static void fill_supplementary_resources(void)
{
    const unsigned short *run = x70_native_supplementary_runs;
    unsigned int i;
    for (; run[1]; run += 2 + run[1])
        for (i = 0; i < run[1]; i++)
            x70_native_supplementary_resources[run[0] + i] = run[2 + i];
}
FM_ON(FM_BootSettings, fill_supplementary_resources);
