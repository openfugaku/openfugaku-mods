#include "profile.h"

#include "x70_cycle_counter.h"

#include "lut3d.h"
#include "fm_caches.h"
#include "x70mod.h"

extern volatile unsigned int kernel_tick_count;

/* The EVF external planes are cached DRAM outside the graphics pool (stream.c
 * owns the ranges). The display reads memory, so the worker cleans each band
 * it stores there. */
extern int FM_Lv3dExternalPlane(unsigned int address);

static int external_output(void)
{
    return FM_Lv3dExternalPlane((unsigned int)FM_Lv3dOutput);
}


enum {
    SCRATCH_ROWS = 4,
    SCRATCH_WORDS = SCRATCH_ROWS * FM_LV3D_EVF_WIDTH / 2,
};
_Static_assert(SCRATCH_WORDS % 16 == 0, "64-byte copy chunks");
_Static_assert(FM_LV3D_SEGMENT_ROWS % SCRATCH_ROWS == 0, "whole scratch chunks");
_Static_assert((FM_LV3D_EVF_ROWS % SCRATCH_ROWS) * (FM_LV3D_EVF_WIDTH / 2) % 16 == 0,
               "EVF tail band fits 16-word copy chunks");
_Static_assert(FM_LV3D_ROW_WORDS <= FM_LV3D_EVF_WIDTH / 2, "an LCD row fits the group rows");
_Static_assert(FM_LV3D_ROW_WORDS >= 24 && FM_LV3D_EVF_WIDTH / 2 >= 24,
               "at least two edge pairs per row");
_Static_assert(SCRATCH_ROWS * FM_LV3D_ROW_WORDS % 16 == 0 &&
               (FM_LV3D_EVF_WIDTH / 2) % 16 == 0, "whole output copy chunks");

/* Per-row PMU profiling is off by default (~900 fewer CP15 reads/frame on EVF);
 * job-level FM_LV3D_JOB timing still runs every frame for stream.c pacing. */
X70_SHARED unsigned int FM_Lv3dProfileDetailed;

static struct lut3d_rgb lut X70_DATA_REGION_ZERO(lv3d_interpolation);
static unsigned int scratch[SCRATCH_WORDS]
    X70_DATA_REGION_BULK(lv3d_band) __attribute__((aligned(64)));

static inline unsigned int profile_cycles(int enabled)
{
    return enabled ? x70_cycles_read_local() : 0;
}

static inline void copy_words(unsigned int *dst, const unsigned int *src, unsigned int words)
{
    __asm__ volatile(
        "1: vld1.8 {d0-d3}, [%[src] :128]!\n\t"
        "vld1.8 {d4-d7}, [%[src] :128]!\n\t"
        "subs %[words], %[words], #16\n\t"
        "vst1.8 {d0-d3}, [%[dst] :128]!\n\t"
        "vst1.8 {d4-d7}, [%[dst] :128]!\n\t"
        "bne 1b"
        : [dst] "+&r"(dst), [src] "+&r"(src), [words] "+&r"(words)
        :: "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "cc", "memory");
}

/* One row: an LCD row (360 words) is not a whole number of copy_words'
 * 16-word chunks. */
_Static_assert(FM_LV3D_ROW_WORDS % 8 == 0 && FM_LV3D_EVF_WIDTH / 2 % 8 == 0, "32-byte row chunks");
static inline void copy_row(unsigned int *dst, const unsigned int *src, unsigned int words)
{
    __asm__ volatile(
        "1: vld1.8 {d0-d3}, [%[src] :128]!\n\t"
        "subs %[words], %[words], #8\n\t"
        "vst1.8 {d0-d3}, [%[dst] :128]!\n\t"
        "bne 1b"
        : [dst] "+&r"(dst), [src] "+&r"(src), [words] "+&r"(words)
        :: "d0", "d1", "d2", "d3", "cc", "memory");
}

static inline void copy_source_to(unsigned int *dst, unsigned int offset, unsigned int words)
{
    /* The segment's lines were just invalidated, so every one comes from DRAM.
     * Ask for them four lines ahead. A line asked for past the segment is
     * invalidated again before it is read. */
    const unsigned int *src = (const unsigned int *)FM_Lv3dSource + offset;
    __asm__ volatile(
        "1: pld [%[src], #256]\n\t"
        "vld1.8 {d0-d3}, [%[src] :128]!\n\t"
        "vld1.8 {d4-d7}, [%[src] :128]!\n\t"
        "subs %[words], %[words], #16\n\t"
        "vst1.8 {d0-d3}, [%[dst] :128]!\n\t"
        "vst1.8 {d4-d7}, [%[dst] :128]!\n\t"
        "bne 1b"
        : [dst] "+&r"(dst), [src] "+&r"(src), [words] "+&r"(words)
        :: "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "cc", "memory");
}

__attribute__((noinline))
void FM_Lv3dCopySource(unsigned int offset, unsigned int words)
{
    copy_source_to(scratch, offset, words);
}

static inline void desaturate_words(unsigned int *dst, unsigned int words)
{
    unsigned int mask = 0x0000ffffu;
    unsigned int chroma = 0x80800000u;
    __asm__ volatile(
        "vdup.32 q4, %[mask]\n\t"
        "vdup.32 q5, %[chroma]\n\t"
        "1: vld1.32 {d0-d3}, [%[dst] :128]\n\t"
        "vand q0, q0, q4\n\t"
        "vand q1, q1, q4\n\t"
        "vorr q0, q0, q5\n\t"
        "vorr q1, q1, q5\n\t"
        "vst1.32 {d0-d3}, [%[dst] :128]!\n\t"
        "vld1.32 {d4-d7}, [%[dst] :128]\n\t"
        "vand q2, q2, q4\n\t"
        "vand q3, q3, q4\n\t"
        "vorr q2, q2, q5\n\t"
        "vorr q3, q3, q5\n\t"
        "subs %[words], %[words], #16\n\t"
        "vst1.32 {d4-d7}, [%[dst] :128]!\n\t"
        "bne 1b"
        : [dst] "+&r"(dst), [words] "+&r"(words)
        : [mask] "r"(mask), [chroma] "r"(chroma)
        : "q0", "q1", "q2", "q3", "q4", "q5", "cc", "memory");
}

static inline void blend_row_opacity(unsigned int *dst, const unsigned int *orig,
                                     unsigned int words, unsigned int opacity)
{
    /* opacity is 1..99: weight and inv = 256 - weight both fit in uint8_t.
     * Exact rounded blend: (orig * inv + dst * weight + 128) >> 8. */
    unsigned int w = (opacity * 256u + 50u) / 100u;
    if (!w) w = 1u;
    if (w > 255u) w = 255u;
    unsigned int inv = 256u - w;
    __asm__ volatile(
        "vdup.8 d6, %[inv]\n\t"
        "vdup.8 d7, %[w]\n\t"
        "1: vld1.8 {d0-d3}, [%[orig] :128]!\n\t"
        "vld1.8 {d4-d5}, [%[dst] :128]\n\t"
        "vmull.u8 q4, d0, d6\n\t"
        "vmlal.u8 q4, d4, d7\n\t"
        "vrshrn.i16 d4, q4, #8\n\t"
        "vmull.u8 q5, d1, d6\n\t"
        "vmlal.u8 q5, d5, d7\n\t"
        "vrshrn.i16 d5, q5, #8\n\t"
        "vst1.8 {d4-d5}, [%[dst] :128]!\n\t"
        "vld1.8 {d4-d5}, [%[dst] :128]\n\t"
        "vmull.u8 q4, d2, d6\n\t"
        "vmlal.u8 q4, d4, d7\n\t"
        "vrshrn.i16 d4, q4, #8\n\t"
        "vmull.u8 q5, d3, d6\n\t"
        "vmlal.u8 q5, d5, d7\n\t"
        "vrshrn.i16 d5, q5, #8\n\t"
        "subs %[words], %[words], #8\n\t"
        "vst1.8 {d4-d5}, [%[dst] :128]!\n\t"
        "bne 1b"
        : [dst] "+&r"(dst), [orig] "+&r"(orig), [words] "+&r"(words)
        : [inv] "r"(inv), [w] "r"(w)
        : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "q4", "q5", "cc", "memory");
}

/* Rows go in groups: LCD uses 3, EVF (682 rows) uses 4 to trim 25% of delta
 * walks with negligible visual loss on the finer EVF panel. The first row
 * takes the delta walk; the rest reuse its change where input matches within
 * sad8 (FM_Lut3dReuseRow). The first row's input and output are kept across
 * bands; a job always starts at row 0. */
enum { LCD_ROW_GROUP = 3, EVF_ROW_GROUP = 4 };
static unsigned int group_input[FM_LV3D_EVF_WIDTH / 2]
    X70_DATA_REGION_BULK(lv3d_band) __attribute__((aligned(64)));
static unsigned int group_output[FM_LV3D_EVF_WIDTH / 2]
    X70_DATA_REGION_BULK(lv3d_band) __attribute__((aligned(64)));

/* A reused row's own input: spans that differ from the group's first row go through the LUT
 * at full strength, so each row blends its full-strength result with its own input. */
static unsigned int row_input[FM_LV3D_EVF_WIDTH / 2]
    X70_DATA_REGION_BULK(lv3d_band) __attribute__((aligned(64)));

/* first_row: the frame row of the band's first row. */
static inline __attribute__((always_inline))
void render_band(unsigned int *band_buf, const unsigned int *nodes, unsigned int opacity,
                 unsigned int cycles[FM_LV3D_PHASES], int profiling,
                 unsigned int row_words, unsigned int band_words,
                 unsigned int first_row, unsigned int row_group)
{
    if (nodes) {
        unsigned int edges[2 * (row_words / 8 - 1)];
        const int blend = opacity && opacity < 100u;
        for (unsigned int row = 0; row < band_words; row += row_words) {
            unsigned int *words = band_buf + row;
            unsigned int start = profile_cycles(profiling);
            unsigned int y = first_row + row / row_words;
            if (y % row_group) {
                if (blend) copy_row(row_input, words, row_words);
                FM_Lut3dReuseRow(&lut, words, group_input, group_output, row_words,
                                 LUT3D_ROUND_NEAREST);
                if (blend) blend_row_opacity(words, row_input, row_words, opacity);
                cycles[FM_LV3D_DELTA] += profile_cycles(profiling) - start;
                continue;
            }
            copy_row(group_input, words, row_words);
            unsigned int *saved = edges;
            const unsigned int *edge = words + 7;
            unsigned int pairs = row_words / 8 - 1;
            /* Save the odd edge first so every vector store writes two
             * complete pairs, including the final one on EVF rows. */
            if (pairs & 1) {
                *saved++ = edge[0];
                *saved++ = edge[1];
                edge += 8;
                --pairs;
            }
            const unsigned int stride = 8 * sizeof(*edge);
            __asm__ volatile(
                "1: vld1.32 {d0}, [%[edge]], %[stride]\n\t"
                "vld1.32 {d1}, [%[edge]], %[stride]\n\t"
                "vst1.32 {d0-d1}, [%[saved]]!\n\t"
                "subs %[pairs], %[pairs], #2\n\t"
                "bne 1b"
                : [edge] "+&r"(edge), [saved] "+&r"(saved), [pairs] "+&r"(pairs)
                : [stride] "r"(stride)
                : "d0", "d1", "cc", "memory");
            unsigned int captured = profile_cycles(profiling);
            FM_Lut3dLiveDelta(&lut, words, words + row_words, LUT3D_ROUND_NEAREST);
            unsigned int mapped = profile_cycles(profiling);
            FM_Lut3dSmoothSpans(words, edges, row_words);
            cycles[FM_LV3D_EDGE_CAPTURE] += captured - start;
            cycles[FM_LV3D_DELTA] += mapped - captured;
            cycles[FM_LV3D_SMOOTH] += profile_cycles(profiling) - mapped;
            copy_row(group_output, words, row_words);
            if (blend) blend_row_opacity(words, group_input, row_words, opacity);
        }
    }
}

__attribute__((noinline))
void FM_Lv3dRenderBand(const unsigned int *nodes, unsigned int opacity,
                      unsigned int cycles[FM_LV3D_PHASES], int profiling, unsigned int first_row)
{
    render_band(scratch, nodes, opacity, cycles, profiling, FM_LV3D_ROW_WORDS,
                SCRATCH_ROWS * FM_LV3D_ROW_WORDS, first_row, LCD_ROW_GROUP);
}

static __attribute__((noinline)) void render_evf_band(unsigned int *band_buf,
    const unsigned int *nodes, unsigned int opacity,
    unsigned int cycles[FM_LV3D_PHASES], int profiling, unsigned int words, unsigned int first_row)
{
    render_band(band_buf, nodes, opacity, cycles, profiling, FM_LV3D_EVF_WIDTH / 2,
                words, first_row, EVF_ROW_GROUP);
}

static inline void copy_gray_words(unsigned int *dst, const unsigned int *src, unsigned int words)
{
    /* Preserve both luma bytes and replace Cb/Cr as each chunk is copied. */
    __asm__ volatile(
        "vmov.i8 q8, #0x80\n\t"
        "vmov.i8 q9, #0xff\n\t"
        "vshl.i32 q9, q9, #16\n\t"
        "1: vld1.8 {d0-d3}, [%[src] :128]!\n\t"
        "vld1.8 {d4-d7}, [%[src] :128]!\n\t"
        "vbit q0, q8, q9\n\t"
        "vbit q1, q8, q9\n\t"
        "vbit q2, q8, q9\n\t"
        "vbit q3, q8, q9\n\t"
        "subs %[words], %[words], #16\n\t"
        "vst1.8 {d0-d3}, [%[dst] :128]!\n\t"
        "vst1.8 {d4-d7}, [%[dst] :128]!\n\t"
        "bne 1b"
        : [dst] "+&r"(dst), [src] "+&r"(src), [words] "+&r"(words)
        :: "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7",
           "d16", "d17", "d18", "d19", "cc", "memory");
}

__attribute__((noinline))
void FM_Lv3dStoreBand(unsigned int offset, unsigned int words, unsigned int gray)
{
    unsigned int *output = FM_Lv3dOutput + offset;
    if (gray) copy_gray_words(output, scratch, words);
    else copy_words(output, scratch, words);
}

__attribute__((noinline))
void FM_Lv3dInvalidateSegment(unsigned int offset, unsigned int words)
{
    FM_Caches_transfer((const unsigned int *)FM_Lv3dSource + offset,
                       words * sizeof(unsigned int), FM_CACHES_INVALIDATE, FM_CACHES_NONE);
}

/* Returns nonzero when the plane's pool was reset: nothing more is stored. */
static __attribute__((noinline)) unsigned int process_segment(unsigned int offset, unsigned int end,
                            unsigned int row_words, const unsigned int *nodes, unsigned int gray,
                            unsigned int opacity, unsigned int ticks[BAND_PHASES],
                            unsigned int cycles[FM_LV3D_PHASES], int profiling)
{
    unsigned int begin = kernel_tick_count;
    unsigned int phase_start = profile_cycles(profiling);
    int external = external_output();
    FM_Lv3dInvalidateSegment(offset, end - offset);
    cycles[FM_LV3D_INVALIDATE] += profile_cycles(profiling) - phase_start;
    ticks[BAND_READ] += kernel_tick_count - begin;
    int detailed = profiling && FM_Lv3dProfileDetailed;
    for (unsigned int band = SCRATCH_ROWS * row_words; offset < end; offset += band) {
        if (band > end - offset) band = end - offset;
        begin = kernel_tick_count;
        phase_start = profile_cycles(detailed);
        if (external && row_words != FM_LV3D_ROW_WORDS) {
            /* EVF external planes are cached DRAM: transform directly in the
             * output plane in L1 cache and clean once, skipping the scratch
             * store copy (~1.4 MB/frame saved). */
            if (!FM_Lv3dStoreBegin()) return LEASE_LOST;
            unsigned int *dst = FM_Lv3dOutput + offset;
            copy_source_to(dst, offset, band);
            cycles[FM_LV3D_READ_COPY] += profile_cycles(detailed) - phase_start;
            unsigned int copied = kernel_tick_count;
            render_evf_band(dst, nodes, opacity, cycles, detailed, band, offset / row_words);
            if (gray) desaturate_words(dst, band);
            unsigned int transformed = kernel_tick_count;
            phase_start = profile_cycles(detailed);
            FM_Caches_transfer(dst, band * sizeof(unsigned int), FM_CACHES_CLEAN, FM_CACHES_NONE);
            FM_Lv3dStoreEnd();
            cycles[FM_LV3D_STORE] += profile_cycles(detailed) - phase_start;
            ticks[BAND_READ] += copied - begin;
            ticks[BAND_TRANSFORM] += transformed - copied;
            ticks[BAND_STORE] += kernel_tick_count - transformed;
            continue;
        }
        FM_Lv3dCopySource(offset, band);
        cycles[FM_LV3D_READ_COPY] += profile_cycles(detailed) - phase_start;
        unsigned int copied = kernel_tick_count;
        if (row_words == FM_LV3D_ROW_WORDS) FM_Lv3dRenderBand(nodes, opacity, cycles, detailed, offset / row_words);
        else render_evf_band(scratch, nodes, opacity, cycles, detailed, band, offset / row_words);
        unsigned int transformed = kernel_tick_count;
        phase_start = profile_cycles(detailed);
        /* Stock may reset the graphics pool from the other core. The gate
         * keeps that reset out for the length of this one copy. */
        if (!FM_Lv3dStoreBegin()) return LEASE_LOST;
        FM_Lv3dStoreBand(offset, band, gray);
        if (external)
            FM_Caches_transfer(FM_Lv3dOutput + offset, band * sizeof(unsigned int), FM_CACHES_CLEAN, FM_CACHES_NONE);
        FM_Lv3dStoreEnd();
        cycles[FM_LV3D_STORE] += profile_cycles(detailed) - phase_start;
        ticks[BAND_READ] += copied - begin;
        ticks[BAND_TRANSFORM] += transformed - copied;
        ticks[BAND_STORE] += kernel_tick_count - transformed;
    }
    return DONE;
}

static void record_timing(const unsigned int ticks[BAND_PHASES])
{
    for (unsigned int i = 0; i < BAND_PHASES; ++i) {
        struct FM_Lv3dTiming *phase = &FM_Lv3dBandTicks[i];
        if (FM_Lv3dTaskRuns == 1 || ticks[i] < phase->min) phase->min = ticks[i];
        if (ticks[i] > phase->max) phase->max = ticks[i];
        phase->last = ticks[i];
    }
}

static void record_job(const unsigned int cycles[FM_LV3D_PHASES], unsigned int status,
                       unsigned int segments, unsigned int smallest, unsigned int largest)
{
    struct FM_Lv3dProfile *profile = &FM_Lv3dProfile;
    profile->segments = segments;
    profile->segment_min = smallest;
    profile->segment_max = largest;
    for (unsigned int i = 0; i < FM_LV3D_PHASES; ++i) {
        struct FM_Lv3dStats *phase = &profile->phase[i];
        unsigned int elapsed = cycles[i];
        if (!phase->count || elapsed < phase->min) phase->min = elapsed;
        if (elapsed > phase->max) phase->max = elapsed;
        phase->last = elapsed;
        phase->sum += elapsed;
        ++phase->count;
    }
    unsigned int bucket = cycles[FM_LV3D_JOB] >> 20;
    if (bucket >= FM_LV3D_HISTOGRAM_BUCKETS) bucket = FM_LV3D_HISTOGRAM_BUCKETS - 1;
    unsigned int *histogram = status ? profile->abandoned : profile->finished;
    ++histogram[bucket];
}

static unsigned int render_job(unsigned int revision, unsigned int gray, int evf,
    const unsigned int *(*pin)(unsigned int), void (*unpin)(void),
    unsigned int (*source_status)(void), unsigned int (*job_status)(unsigned int))
{
    unsigned int ticks[BAND_PHASES] = {0};
    unsigned int cycles[FM_LV3D_PHASES] = {0};
    unsigned int segments = 0, smallest = 0, largest = 0;
    struct FM_Lv3dProfile *profile = &FM_Lv3dProfile;
    if (!profile->pmu_status) {
        int status = x70_cycles_enable_local(&profile->pmcr, &profile->pmcntenset);
        profile->pmu_status = status ? status : 1;
    }
    int profiling = profile->pmu_status == 1;
    unsigned int start = profile_cycles(profiling);
    unsigned int status = source_status();
    const unsigned int *nodes = !status && revision ? pin(revision) : 0;
    if (!status && revision && !nodes) status = REVISION_CHANGED;
    if (nodes) {
        /* Prepared tables share their grid. Only the pinned nodes change. */
        if (!lut.nodes)
            (void)lut3d_rgb_init(&lut, nodes, 17, FM_Lut3dPreparedKnots, 163, 326);
        lut.nodes = nodes;
    }
    const unsigned int opacity = (revision >> 20) ? (revision >> 20) : 100u;
    const unsigned int row_words = evf ? FM_LV3D_EVF_WIDTH / 2 : FM_LV3D_ROW_WORDS;
    const unsigned int frame_words = evf ? FM_LV3D_EVF_ROWS * (FM_LV3D_EVF_WIDTH / 2)
                                         : FM_LV3D_ROWS * FM_LV3D_ROW_WORDS;
    const unsigned int segment_words = FM_LV3D_SEGMENT_ROWS * row_words;
    for (unsigned int offset = 0; !status && offset < frame_words; offset += segment_words) {
        unsigned int end = offset + segment_words;
        if (end > frame_words) end = frame_words;
        unsigned int segment_start = profile_cycles(profiling);
        status = process_segment(offset, end, row_words, nodes, gray, opacity, ticks, cycles, profiling);
        unsigned int elapsed = profile_cycles(profiling) - segment_start;
        if (!segments || elapsed < smallest) smallest = elapsed;
        if (elapsed > largest) largest = elapsed;
        ++segments;
        if (!status)
            status = end == frame_words
                ? job_status(DEADLINE_MISSED) : source_status();
    }
    if (nodes) unpin();
    if (segments) {
        __asm__ volatile("dsb sy" ::: "memory");
        if (!status) status = job_status(DEADLINE_MISSED);
    }
    cycles[FM_LV3D_JOB] = profile_cycles(profiling) - start;
    if (profiling) record_job(cycles, status, segments, smallest, largest);
    record_timing(ticks);
    return status;
}

unsigned int (*const FM_Lv3dRenderJob)(unsigned int, unsigned int, int,
    const unsigned int *(*)(unsigned int), void (*)(void),
    unsigned int (*)(void), unsigned int (*)(unsigned int)) = render_job;
