/* plane_bands.c in place with core 1 on a second thread. The pass is not idempotent and depends on the byte's row and
 * column, so a plane equal to the reference had every byte passed over exactly once. Checked over every number of tiles
 * core 1 can finish before it stops, over free-running cores, and over heights that are not a multiple of a tile's rows
 * and widths that are not one of its width: core 1 works and maintains its cache only inside a masked section, one claim
 * each, and touches no byte of another claim; CPU0 finishes a band core 1 left partway only after core 1 has stopped. */
#define __asm__
#define volatile(...) __sync_synchronize()
#include "../plane_bands.c"
#undef volatile
#undef __asm__
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>

enum { STRIDE = 1056, ROW_BYTES = 1000, HEIGHT = 75, BANDS = 2, TILE = 256, TILE_ROWS = 8 };
static _Alignas(32) unsigned char storage[HEIGHT * STRIDE + 64];
static unsigned char original[sizeof storage], expected[sizeof storage];
static unsigned char *plane;

unsigned int volatile diagnostic_trace_tick_register;
static struct FM_CoreJob core1;
static struct x70_plane_bands_counters counters;
static struct x70_plane_bands bands;

static pthread_t worker;
static struct band_job job;
static int refuse;                          /* no worker slot */
static unsigned int allowance;              /* claims core 1 may start before it sees itself canceled */
static _Thread_local unsigned int in_section, claims, on_core1;
static unsigned int volatile stopped, tiles_by_cpu0, spin;

unsigned int mask_interrupts(void) { assert(!in_section); in_section = 1; return 0; }
unsigned int masked(void) { return in_section; }
void restore_interrupts(unsigned int cpsr) { assert(in_section && !cpsr); in_section = 0; }

static void *run_core1(void *unused)
{
    (void)unused;
    on_core1 = 1;
    in_place(&job);
    assert(!in_section);
    stopped = 1;
    __sync_synchronize();
    core1.done = job.nonce;
    return 0;
}

unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *c, FM_CoreJobFunction function, void *payload, unsigned char length)
{
    assert(function == x70_plane_bands_job && length == sizeof job);
    if (refuse)
        return 0;
    *(unsigned int *)payload = c->live = c->started = ++c->nonce;
    memcpy(&job, payload, sizeof job);
    assert(job.in_place);
    stopped = 0;
    assert(!pthread_create(&worker, 0, run_core1, 0));
    if (allowance != ~0u)                   /* core 1 first, as far as it goes */
        while (!stopped)
            sched_yield();
    return job.nonce;
}
int FM_CoreJobs_claim(struct FM_CoreJob *c, unsigned int nonce) { (void)c, (void)nonce; return 1; }
int FM_CoreJobs_stillLive(struct FM_CoreJob *c, unsigned int nonce)
{
    return c->live == nonce && claims++ < allowance;
}
void FM_CoreJobs_finish(struct FM_CoreJob *c, unsigned int nonce) { (void)c, (void)nonce; }
int FM_CoreJobs_quarantined(struct FM_CoreJob *c) { (void)c; return 0; }
int FM_CoreJobs_wait(struct FM_CoreJob *c, unsigned int nonce, unsigned int ticks)
{
    (void)ticks;
    while (c->done != nonce)
        sched_yield();
    return 1;
}
void FM_CoreJobs_cancelQuarantine(struct FM_CoreJob *c, unsigned int nonce)
{
    assert(c->done == nonce);
    assert(!pthread_join(worker, 0));
    c->live = 0;
}
void FM_Core1Caches_drop(void) {}
void FM_cacheCopyLines(void *to, const void *from, unsigned int bytes) { (void)to, (void)from, (void)bytes; assert(0); }

/* Whole lines: the copy scheme's buffers, unused in place, and the pass's shared bytes, of which it has none. */
int (FM_Caches_transfer)(const void *start, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    (void)kind, (void)flags;
    assert(!start && !bytes && !on_core1);
    return 1;
}

static const unsigned char *claimed_tile(unsigned int claim, unsigned int *bytes)
{
    const unsigned int strips = (ROW_BYTES + TILE - 1u) / TILE, at = claim % strips * TILE;
    *bytes = ROW_BYTES - at < TILE ? ROW_BYTES - at : TILE;
    return plane + claim / strips * TILE_ROWS * STRIDE + at;
}

int FM_Caches_transferEnclosing(const void *start, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    if (on_core1) {
        /* One row of the claim it holds, neither walking nor reaching past it. */
        unsigned int width;
        const unsigned char *tile_start = claimed_tile(counters.claimed - 1u, &width);
        const long offset = (const unsigned char *)start - tile_start;
        assert(in_section && flags == FM_CACHES_NONE && kind != FM_CACHES_CLEAN_INVALIDATE);
        assert(offset >= 0 && offset % STRIDE == 0 && offset / STRIDE < TILE_ROWS && bytes == width);
    }
    return 1;
}

static void pass(unsigned char *first, unsigned int count, unsigned int stride, unsigned int row, unsigned int at,
                 unsigned int bytes)
{
    unsigned int r, i;
    for (r = 0; r < count; ++r)
        for (i = 0; i < bytes; ++i)
            first[r * stride + i] = (unsigned char)(first[r * stride + i] * 3u + row + r + at + i);
    for (i = 0; i < spin; ++i)
        sched_yield();
}
static void rows(const void *context, unsigned char *first, unsigned int count, unsigned int stride, unsigned int row,
                 unsigned int lane)
{
    (void)context;
    assert(!lane && !on_core1 && first == plane + row * STRIDE);
    pass(first, count, stride, row, 0, ROW_BYTES);
}
static void tile(const void *context, unsigned char *first, unsigned int count, unsigned int stride, unsigned int row,
                 unsigned int at, unsigned int bytes, unsigned int lane)
{
    (void)context;
    assert(lane == on_core1 && count == TILE_ROWS && first == plane + row * STRIDE + at);
    if (lane) {
        unsigned int width;
        assert(in_section && first == claimed_tile(counters.claimed - 1u, &width) && bytes == width);
    } else {
        assert(stopped && at + bytes == ROW_BYTES);
        ++tiles_by_cpu0;
    }
    pass(first, count, stride, row, at, bytes);
}

static struct x70_plane_bands_result run(unsigned int height)
{
    struct x70_plane_bands_result result;
    memcpy(storage, original, sizeof storage);
    memcpy(expected, original, sizeof storage);
    plane = expected + (plane - storage);
    pass(plane, height, STRIDE, 0, 0, ROW_BYTES);
    plane = storage + (plane - expected);
    tiles_by_cpu0 = 0;
    assert(!x70_plane_bands_run(&bands, plane, STRIDE, ROW_BYTES, height, &result));
    assert(!memcmp(storage, expected, sizeof storage));
    return result;
}

int main(void)
{
    const unsigned int strips = (ROW_BYTES + TILE - 1u) / TILE;
    unsigned int i, height, stolen = 0, partial = 0;
    struct x70_plane_bands_result result;
    bands = (struct x70_plane_bands){.core1 = &core1, .counters = &counters, .band_rows = BANDS, .rows = rows,
                                     .plane_ready = 1, .tile = tile, .tile_rows = TILE_ROWS, .tile_bytes = TILE};
    srand(3);
    for (i = 0; i < sizeof original; ++i)
        original[i] = (unsigned char)rand();
    plane = storage + 16;                   /* RAW+JPEG's plane: rows start 16 bytes into a line */
    for (height = HEIGHT; height > HEIGHT - TILE_ROWS; --height) {
        const unsigned int all = height / 2u / TILE_ROWS * strips;
        for (allowance = 0; allowance <= all; ++allowance) {
            result = run(height);
            assert(result.in_place && !result.status);
            assert(result.core1_bands == allowance / strips * TILE_ROWS / BANDS);
            assert(tiles_by_cpu0 == (allowance % strips != 0));
        }
    }
    allowance = ~0u;
    for (i = 0; i < 400; ++i) {
        spin = i % 4u;
        result = run(HEIGHT - i % TILE_ROWS);
        stolen += x70_plane_bands_record[(x70_plane_bands_runs - 1u) % X70_PLANE_BANDS_RECORDS][3] != 0;
        partial += tiles_by_cpu0;
    }
    assert(stolen && partial);              /* the cores met, and inside a band */
    refuse = 1;
    assert(run(HEIGHT).status == 1);
    refuse = 0;
    /* A tile that does not divide into bands, or holds part of a cache line, is refused. */
    bands.tile_rows = 3;
    assert(x70_plane_bands_run(&bands, plane, STRIDE, ROW_BYTES, HEIGHT, &result) == -22);
    bands.tile_rows = TILE_ROWS;
    bands.tile_bytes = TILE + 4;
    assert(x70_plane_bands_run(&bands, plane, STRIDE, ROW_BYTES, HEIGHT, &result) == -22);
    return 0;
}
