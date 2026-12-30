#ifndef FOCAL_ASSET_WORK_H
#define FOCAL_ASSET_WORK_H

/* Pacing for long preparation on a task that outranks USB: the yield
 * callback (Focal_AssetYieldFn) waits a tick after each bounded slice of
 * work. The caller supplies its millisecond clock and its wait. */
struct Focal_AssetWork {
    unsigned int (*clock)(void);
    void (*wait)(unsigned int ticks);
    unsigned int last_yield_ms, yielded;
};
void Focal_AssetWork_begin(struct Focal_AssetWork *work, unsigned int (*clock)(void),
                           void (*wait)(unsigned int ticks));
void Focal_AssetWork_yield(void *work);
void Focal_AssetWork_end(struct Focal_AssetWork *work);

#endif
