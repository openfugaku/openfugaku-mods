#include "focal_asset_work.h"
#include "fm_elapsed.h"

/* The longest slice before admitting USB. */
#define FOCAL_ASSET_WORK_MS 32u

/* UILIB/VGLIB outrank USB. Admit it after a bounded work slice at a safe
 * asset boundary, rather than charging a scheduler tick to every asset. */
void Focal_AssetWork_begin(struct Focal_AssetWork *work, unsigned int (*clock)(void),
                           void (*wait)(unsigned int ticks))
{
    work->clock = clock;
    work->wait = wait;
    work->last_yield_ms = clock();
    work->yielded = 0;
}

void Focal_AssetWork_yield(void *opaque)
{
    struct Focal_AssetWork *work = opaque;
    unsigned int now = work->clock();
    if (!FM_Elapsed_waited(now, work->last_yield_ms, FOCAL_ASSET_WORK_MS)) return;
    work->wait(1);
    work->last_yield_ms = work->clock();
    work->yielded = 1;
}

void Focal_AssetWork_end(struct Focal_AssetWork *work)
{
    /* Even fully cached work must admit lower-priority USB. */
    if (!work->yielded) work->wait(1);
}
