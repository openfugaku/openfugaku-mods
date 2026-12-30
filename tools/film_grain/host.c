/* Host adapter: compile exr2/grain.c with store.c unchanged; replace ARM row instructions with
 * scalar byte saturation. Pointer-sized entry avoids ARM32 plane addresses.
 * This checks the C engine, not ARM assembly or cache ordering. */
#include <stdlib.h>
/* Room for the 6000-pixel plane lib/grain/tests/test_store_law.py measures; the EXR II's is 4896 (grain_shared.h). */
#define GRAIN_MAX_GROUPS 3000u
#include "exr2/grain.c"
#include "x70_spare_memory.h"
#include "x70_core1_caches.h"
#include "fm_caches.h"
#include "fm_core_jobs.h"
#include "store.c"

/* LARGE's 28 mm taps and gain at both strengths: the law's own, as the host engine is no body's JPEG path, unless
 * host_large_taps gives a body's (its target's grain_large_taps). */
static short large_taps[3] = {GRAIN_X100VI_LARGE_K0, GRAIN_X100VI_LARGE_K1, GRAIN_X100VI_LARGE_K2};
static unsigned int large_gain = 256u;

void host_large_taps(int k0, int k1, int k2, unsigned int gain)
{
    large_taps[0] = (short)k0;
    large_taps[1] = (short)k1;
    large_taps[2] = (short)k2;
    large_gain = gain;
}

unsigned int grain_large_taps(unsigned int soft, short taps[3])
{
    (void)soft;
    for (unsigned int i = 0; i < 3u; ++i)
        taps[i] = large_taps[i];
    return large_gain;
}

/* lib/spare-memory and lib/core1-caches on the host: plain heap, nothing to drop. */
void *x70_spare_memory_reserve_cached(unsigned int bytes, unsigned int alignment)
{
    void *p = 0;
    return posix_memalign(&p, alignment, bytes) ? 0 : p;
}
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment)
{
    return x70_spare_memory_reserve_cached(bytes, alignment);
}
/* A planned buffer: the build's fixed places are this allocator's blocks here. */
void *x70_spare_memory_reserve_planned(struct fm_memory_place *places, unsigned int count, unsigned int bytes,
                                       unsigned int alignment, unsigned int view)
{
    (void)places; (void)count; (void)view;
    return x70_spare_memory_reserve_cached(bytes, alignment);
}
void x70_spare_memory_release(void *storage) { free(storage); }
int x70_core1_caches_register(const void *storage, unsigned int bytes) { (void)storage; (void)bytes; return 1; }
void x70_core1_caches_unregister(const void *storage) { (void)storage; }
int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                        enum FM_CachesFlags flags)
{
    (void)storage; (void)bytes; (void)kind; (void)flags;
    return 1;
}
/* lib/core1-job on the host: core 1 renews the store at once (its payload address does not fit the job's
 * 32-bit argument here), so the renewal is done by the next prepare. */
unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *c, FM_CoreJobFunction f, void *p, unsigned char n)
{
    const struct store_job *job = p;
    build(job->store, job->seed, job->kernel, &job->store->rings, 0);
    return 1;
}
int FM_CoreJobs_claim(struct FM_CoreJob *c, unsigned int nonce) { return 1; }
void FM_CoreJobs_finish(struct FM_CoreJob *c, unsigned int nonce) {}
int FM_CoreJobs_wait(struct FM_CoreJob *c, unsigned int nonce, unsigned int ticks) { return 1; }
int FM_CoreJobs_join(struct FM_CoreJob *c, unsigned int nonce) { return 1; }
int FM_CoreJobs_joinMoving(struct FM_CoreJob *c, unsigned int nonce, unsigned int still_ticks) { return 1; }
void FM_CoreJobs_step(struct FM_CoreJob *c, unsigned int nonce) {}
void FM_CoreJobs_cancelQuarantine(struct FM_CoreJob *c, unsigned int nonce) {}
int FM_CoreJobs_quarantined(struct FM_CoreJob *c) { return 0; }
void FM_Core1Caches_drop(void) {}

/* Byte-wise saturating add then subtract, as uqadd8 and uqsub8. */
static unsigned int add_sub_bytes(unsigned int data, unsigned int plus, unsigned int minus)
{
    unsigned int out = 0;
    for (unsigned int b = 0; b < 32; b += 8) {
        int v = (int)(data >> b & 0xffu) + (int)(plus >> b & 0xffu);
        v = (v > 255 ? 255 : v) - (int)(minus >> b & 0xffu);
        out |= (unsigned int)(v < 0 ? 0 : v) << b;
    }
    return out;
}

/* x70_grain_row_store* in C: the same table walk the ARM routine makes. */
static void store_row_c(unsigned int *line, unsigned int groups, const unsigned char *noise, const unsigned int *table)
{
    const unsigned char *map = (const unsigned char *)table;
    for (unsigned int g = 0; g < groups; ++g) {
        const unsigned int *entry =
            (const unsigned int *)(map + *(const unsigned short *)(map + (line[g] & 0xf0u)) + noise[g] * 8u);
        line[g] = add_sub_bytes(line[g], entry[0], entry[1]);
    }
}
void x70_grain_row_store(unsigned int *l, unsigned int n, const unsigned char *v, const unsigned int *t) { store_row_c(l, n, v, t); }
void x70_grain_row_store_nopld(unsigned int *l, unsigned int n, const unsigned char *v, const unsigned int *t) { store_row_c(l, n, v, t); }
/* The engine's own walk needs 32-bit plane addresses; host_apply composes each region's rows instead, the reference
 * the ARM rows are tested against (lib/grain/tests/test_store.py). */
void FM_grainRegionRows(unsigned int *line, const unsigned int *table, const struct grain_walk *walk,
                        const struct grain_region *region) { abort(); }
void x70_grain_row_seam(unsigned int *line, unsigned int quads, const unsigned char *noise, const unsigned int *table,
                        const unsigned char *above, const unsigned char *fade) { abort(); }

void host_shot_done(void) { x70_grain_shot_done(); }

/* The table slots store_table can fill for `size` (each distinct amplitude it lists), and how many there are. */
unsigned int host_store_slots(unsigned int size, unsigned int *available)
{
    unsigned int level, earlier, distinct = 0;
    const unsigned short *amplitude = store_amplitude_q8[size];
    for (level = 0; level < GRAIN_LEVELS; ++level) {
        for (earlier = 0; earlier < level && amplitude[earlier] != amplitude[level]; ++earlier)
            ;
        distinct += earlier == level;
    }
    *available = SLOTS - 1u;
    return distinct;
}

/* LARGE's bin pairs for `rows` plane rows of `groups` groups from row 0, as the lanes compose them, after a prepare
 * (lib/grain/tests/test_store_law.py). */
int host_store_noise(unsigned char *out, unsigned int groups, unsigned int rows, unsigned int store_seed,
                     unsigned int layout_seed, unsigned int pair)
{
    /* The store built from store_seed, then laid out by a shot with layout_seed. */
    x70_grain_release();
    if (!x70_grain_prepare(groups * 2u, 58, X70_GRAIN_SIZE_MEDIUM, 0, store_seed, 64, 0, pair) ||
        !x70_grain_prepare(groups * 2u, 58, X70_GRAIN_SIZE_MEDIUM, 0, layout_seed, 64, 0, pair) ||
        !store_active)
        return 0;
    struct store_lane *lane = &grain_store_buffer->lanes[0];
    unsigned int regions = (groups + REGION_GROUPS - 1u) / REGION_GROUPS;
    for (unsigned int row = 0; row < rows; ++row) {
        band_views(lane, grain_store_buffer, layout_seed, row / REGION, regions);
        for (unsigned int j = 0; j < regions; ++j) {
            unsigned int at = j * REGION_GROUPS, count = groups - at < REGION_GROUPS ? groups - at : REGION_GROUPS;
            compose_region(lane, grain_store_buffer, j, row % REGION);
            for (unsigned int g = 0; g < count; ++g)
                out[row * groups + at + g] = lane->line[g];
        }
    }
    return 1;
}

/* The store's two planes, each 256 rows of 128 pair bytes. */
void host_store(unsigned char *s, unsigned char *t)
{
    for (unsigned int i = 0; i < STORE * STORE_GROUPS; ++i) {
        s[i] = grain_store_buffer->s[i];
        t[i] = grain_store_buffer->t[i];
    }
}

void host_apply(unsigned char *data, unsigned int pitch, unsigned int width,
                unsigned int first, unsigned int count, unsigned int strength,
                unsigned int size, unsigned int seed, unsigned int pairs, unsigned int lane,
                unsigned int zoom, unsigned int pair)
{
    if (!x70_grain_prepare(width, strength, size, zoom, seed, pairs, 0, pair))
        return;
    if (store_active) {
        /* FM_GrainStore_tile's composed rows with a host pointer for the plane. */
        struct store_lane *state = &grain_store_buffer->lanes[lane & 1u];
        unsigned int groups = width / 2, regions = (groups + REGION_GROUPS - 1u) / REGION_GROUPS;
        for (unsigned int y = first; y < first + count; ++y) {
            unsigned int *line = (unsigned int *)(data + (y - first) * pitch);
            band_views(state, grain_store_buffer, layout_seed, y / REGION, regions);
            for (unsigned int j = 0; j < regions; ++j) {
                unsigned int at = j * REGION_GROUPS;
                compose_region(state, grain_store_buffer, j, y % REGION);
                apply_pairs(line + at, groups - at < REGION_GROUPS ? groups - at : REGION_GROUPS, state->line,
                             X70_GRAIN_PATH_CACHED);
            }
        }
    }
}
