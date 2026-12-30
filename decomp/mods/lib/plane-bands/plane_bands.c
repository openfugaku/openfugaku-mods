/* Row-local plane passes split between CPU0 and core 1 (include/x70_plane_bands.h).
 * In place, core 1 writes its claimed bands into the plane, each inside one
 * interrupt-masked section, so no store of a band can come after it is
 * published; otherwise core 1 works in a private double buffer that CPU0
 * copies (lib/core1-job's ownership rule). The copy scheme is film grain's
 * (lib/grain/plane.c), with the pass as a callback. */
#include "x70mod.h"
#include "fm_caches.h"
#include "fm_cache_copy.h"
#include "fm_core_jobs.h"
#include "x70_core1_caches.h"
#include "fm_core1_hand_back.h"
#include "x70_plane_bands.h"
#include "fm_capture_progress.h"
#include "fm_band_plan.h"
#include "gen/plane_bands_target.generated.h"

/* 10 ms kernel tick. */
extern volatile unsigned int diagnostic_trace_tick_register;
#define DEADLINE_TICKS 11u                   /* copy: at least 100 ms after CPU0's rows */
#define BAND_TICKS 6u                        /* in place: a claimed band, masked, takes about 1 ms */
#define LINE 32u
#define UNCACHED_ALIAS PLANE_BANDS_UNCACHED_ALIAS   /* the target's uncached_alias */

X70_SHARED volatile unsigned int x70_plane_bands_runs;
X70_SHARED volatile unsigned int x70_plane_bands_record[X70_PLANE_BANDS_RECORDS][4];

/* Without plane-bands/meet: the copy scheme's fixed half. */
__attribute__((weak)) int x70_plane_bands_meet_enabled(void)
{
    return 0;
}

/* A band buffer's extent in whole lines: each buffer starts on a line and
 * owns buffer_bytes, at least this many (x70_plane_bands_run checks). */
static unsigned int buffer_lines(unsigned int bytes)
{
    return (bytes + LINE - 1) & ~(LINE - 1);
}

struct band_job {
    unsigned int nonce;
    const struct x70_plane_bands *bands;
    unsigned char *plane;
    unsigned int stride, row_bytes, count, in_place, meet;
};

/* How one traversal in place divides the plane: bands of `rows` rows, each claimed in `strips` steps of `bytes` of
 * every row (the last one narrower). Without tiles, one step the row wide. */
struct layout {
    unsigned int rows, strips, bytes;
};

static int tiled(const struct x70_plane_bands *b)
{
    return b->tile && b->tile_rows;
}

static struct layout layout_of(const struct x70_plane_bands *b, unsigned int row_bytes, unsigned int in_place)
{
    struct layout l = {b->band_rows, 1, row_bytes};
    if (in_place && tiled(b)) {
        l.rows = b->tile_rows;
        l.bytes = b->tile_bytes;
        l.strips = 0;
        while (l.strips * l.bytes < row_bytes)
            ++l.strips;
    }
    return l;
}

#ifdef __arm__
static unsigned int mask_interrupts(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid if" : "=r"(cpsr) :: "memory");
    return cpsr;
}

/* 1 when IRQ and FIQ are masked now (CPS is ignored outside privileged modes). */
static unsigned int masked(void)
{
    unsigned int cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr) :: "memory");
    return (cpsr & 0xc0u) == 0xc0u;
}

static void restore_interrupts(unsigned int cpsr)
{
    __asm__ volatile("msr cpsr_c, %0" :: "r"(cpsr) : "memory");
}
#else   /* tests/tiles_check.c */
unsigned int mask_interrupts(void);
unsigned int masked(void);
void restore_interrupts(unsigned int cpsr);
#endif

/* Core 1, in place. A band is claimed (store, dsb, read the limit, the
 * handshake of lib/core1-job) only with interrupts masked, and the section
 * ends after its lines are clean and it is published: once CPU0 sees a
 * claim, the band is done within a band's time and nothing of it is left
 * in this core's cache to be written back later. A claim at or past CPU0's
 * limit is withdrawn, and the job ends. With tiles the claims are tiles,
 * band by band and left to right. */
static void in_place(const struct band_job *job)
{
    const struct x70_plane_bands *b = job->bands;
    struct x70_plane_bands_counters *c = b->counters;
    const struct layout l = layout_of(b, job->row_bytes, 1);
    unsigned int claim, first = 0, strip = 0, r;
    for (claim = 0; claim < job->count; ++claim) {
        unsigned int at = strip * l.bytes, bytes = job->row_bytes - at < l.bytes ? job->row_bytes - at : l.bytes;
        unsigned char *rows = job->plane + first * job->stride + at;
        unsigned int cpsr = mask_interrupts();
        c->claimed = claim + 1;
        __asm__ volatile("dsb" ::: "memory");
        if (claim >= c->limit || !masked() || !FM_CoreJobs_stillLive(b->core1, job->nonce)) {
            c->claimed = claim;
            __asm__ volatile("dsb" ::: "memory");
            restore_interrupts(cpsr);
            return;
        }
        /* This core's copies of the claim's lines are from an earlier shot (the same addresses), or clean ones it
         * read beside its last tile. After the pass, the lines of this claim only, not the next band's first. The
         * rows are the plane's: their edge lines hold no other row's pixels
         * (FM_band_one_row_a_line), only bytes outside the rectangle that nobody writes during the run, or this
         * core's own tile beside this one: CPU0 takes whole bands. */
        if (l.strips == 1) {
            unsigned int span = (l.rows - 1) * job->stride + bytes;
            FM_Caches_transferEnclosing(rows, span, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
            b->rows(b->context, rows, l.rows, job->stride, first, 1);
            FM_Caches_transferEnclosing(rows, span, FM_CACHES_CLEAN, FM_CACHES_NONE);
        } else {
            for (r = 0; r < l.rows; ++r)
                FM_Caches_transferEnclosing(rows + r * job->stride, bytes, FM_CACHES_INVALIDATE,
                                            FM_CACHES_NONE);
            b->tile(b->context, rows, l.rows, job->stride, first, at, bytes, 1);
            for (r = 0; r < l.rows; ++r)
                FM_Caches_transferEnclosing(rows + r * job->stride, bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
        }
        c->published = claim + 1;
        __asm__ volatile("dsb" ::: "memory");
        restore_interrupts(cpsr);
        if (++strip == l.strips) {
            strip = 0;
            first += l.rows;
        }
    }
}

/* Core 1, copy: each band into a private buffer, run there, published for
 * CPU0 to copy. Meeting, each band is claimed first (store, dsb, read the
 * limit, as in place); a claim at or past CPU0's limit is withdrawn. */
static void copied(const struct band_job *job, unsigned int bytes)
{
    const struct x70_plane_bands *b = job->bands;
    struct x70_plane_bands_counters *c = b->counters;
    unsigned int band;
    for (band = 0; band < job->count; ++band) {
        unsigned char *buffer = b->buffers[band & 1u];
        const unsigned char *rows = job->plane + band * bytes;
        while (c->copied + 2 <= band && b->core1->live == job->nonce)
            ;
        if (band && !FM_CoreJobs_stillLive(b->core1, job->nonce))
            return;
        if (job->meet) {
            c->claimed = band + 1;
            __asm__ volatile("dsb" ::: "memory");
            if (band >= c->limit) {
                c->claimed = band;
                __asm__ volatile("dsb" ::: "memory");
                return;
            }
        }
        /* The plane's rows, read only. */
        FM_Caches_transferEnclosing(rows, bytes, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        FM_cacheCopyLines(buffer, rows, bytes);
        b->rows(b->context, buffer, b->band_rows, job->stride, band * b->band_rows, 1);
        FM_Caches_transfer(buffer, buffer_lines(bytes), FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
        __asm__ volatile("dsb" ::: "memory");
        c->published = band + 1;
    }
}

unsigned int x70_plane_bands_job(unsigned int payload, unsigned char length)
{
    const struct band_job *job = (const struct band_job *)payload;
    unsigned int bytes;
    if (length != sizeof(*job) || !FM_CoreJobs_claim(job->bands->core1, job->nonce))
        return 0;
    bytes = job->bands->band_rows * job->stride;
    /* What core 1 holds of the tables is from an earlier shot (the same
     * addresses every shot) and stale: FujiMod's cached memory by line, never
     * a whole-cache walk, which would write back stock's lines too
     * (lib/core1-caches). Each band's rows are invalidated just before this
     * core reads them; nothing writes them in between (CPU0 writes only its
     * own rows, bands it took from the top and, copying, bands this core
     * already published). */
    FM_Core1Caches_drop();
    if (job->in_place)
        in_place(job);
    else
        copied(job, bytes);
    FM_Core1Caches_finish(job->bands->core1, job->nonce);
    return 0;
}
FM_CORE1_DISPATCH(x70_plane_bands_job);  /* each x70_plane_bands' rows: lib/still-passes/exr2/workers rows.c and light.c's composite_band */

/* Copy published bands copied..limit-1 into the plane, through the
 * uncached alias: a cached copy would first fill every line it writes from
 * memory (write-allocate), a third transfer per line on top of reading the
 * buffer and writing the plane. CPU0 holds no dirty line of these rows (it
 * only read some for the analysis); x70_plane_bands_run drops its stale
 * clean ones at the end. A line shared with CPU0's first row (a plane 16
 * bytes into a line) is written back from CPU0's cache later, but its bytes
 * on this side lie outside the rectangle, which no pass changes. */
static void copy(const struct x70_plane_bands *b, unsigned char *plane, unsigned int stride, unsigned int limit)
{
    struct x70_plane_bands_counters *c = b->counters;
    unsigned int bytes = b->band_rows * stride, ready = c->published;
    __asm__ volatile("dmb" ::: "memory");
    if (ready > limit)
        ready = limit;
    while (c->copied < ready) {
        unsigned int band = c->copied;
        FM_Caches_transfer(b->buffers[band & 1u], buffer_lines(bytes), FM_CACHES_INVALIDATE, FM_CACHES_NONE);
        FM_cacheCopyLines((unsigned char *)((unsigned int)(plane + band * bytes) | UNCACHED_ALIAS),
                                 b->buffers[band & 1u], bytes);
        __asm__ volatile("dmb" ::: "memory");
        c->copied = band + 1;
    }
}

/* CPU0, copy scheme, after its own rows: the bounded wait, then the rest. */
static void join_copied(const struct x70_plane_bands *b, unsigned char *plane, unsigned int stride,
                        unsigned int bands, unsigned int nonce, struct x70_plane_bands_result *result)
{
    struct x70_plane_bands_counters *c = b->counters;
    FM_CaptureBandProgress(b, FM_PHASE_PUBLISH_WAIT);
    unsigned int start = diagnostic_trace_tick_register;
    while (c->copied < bands || b->core1->done != nonce) {
        if (diagnostic_trace_tick_register - start >= DEADLINE_TICKS) {
            result->status = 2;
            break;
        }
        copy(b, plane, stride, bands);
    }
    /* Finished, or canceled at the deadline: snapshot what was published once;
     * later publications belong to the quarantined job. */
    FM_CaptureBandProgress(b, FM_PHASE_CANCEL);
    FM_CoreJobs_cancelQuarantine(b->core1, nonce);
    copy(b, plane, stride, bands);
    result->core1_bands = c->copied;
    if (c->copied < bands) {
        FM_CaptureBandProgress(b, FM_PHASE_LOCAL_ROWS);
        b->rows(b->context, plane + c->copied * b->band_rows * stride, (bands - c->copied) * b->band_rows, stride,
                c->copied * b->band_rows, 0);
    }
}

/* CPU0, copy scheme meeting core 1, after its own rows: take core 1's
 * bands from the top until one is claimed (as join_in_place; core 1 never
 * writes the plane here, so CPU0 runs them in the plane), then the bounded
 * wait for the bands core 1 holds, the copy, and the rest. Returns the bands
 * CPU0 took. */
static unsigned int join_met(const struct x70_plane_bands *b, unsigned char *plane, unsigned int stride,
                             unsigned int bands, unsigned int nonce, struct x70_plane_bands_result *result)
{
    struct x70_plane_bands_counters *c = b->counters;
    unsigned int bytes = b->band_rows * stride, next = bands, start;
    while (next) {
        c->limit = next - 1;
        __asm__ volatile("dsb" ::: "memory");
        if (c->claimed >= next)
            break;
        --next;
        copy(b, plane, stride, next);
        b->rows(b->context, plane + next * bytes, b->band_rows, stride, next * b->band_rows, 0);
    }
    FM_CaptureBandProgress(b, FM_PHASE_PUBLISH_WAIT);
    start = diagnostic_trace_tick_register;
    while (c->copied < next) {
        if (diagnostic_trace_tick_register - start >= DEADLINE_TICKS) {
            result->status = 2;
            break;
        }
        copy(b, plane, stride, next);
    }
    /* Core 1 withdraws its next claim and finishes within microseconds. */
    if (b->core1->started == nonce) {
        FM_CaptureBandProgress(b, FM_PHASE_SETTLE);
        (void)FM_CoreJobs_wait(b->core1, nonce, FM_CORE1_SETTLE_TICKS);
    }
    FM_CaptureBandProgress(b, FM_PHASE_CANCEL);
    FM_CoreJobs_cancelQuarantine(b->core1, nonce);
    copy(b, plane, stride, next);
    result->core1_bands = c->copied;
    if (c->copied < next) {
        FM_CaptureBandProgress(b, FM_PHASE_LOCAL_ROWS);
        b->rows(b->context, plane + c->copied * bytes, (next - c->copied) * b->band_rows, stride,
                c->copied * b->band_rows, 0);
    }
    return bands - next;
}

/* CPU0, in place, after its own rows: take core 1's bands from the top
 * until one is claimed (lower the limit, dsb, read the claim: core 1 stores
 * its claim before reading the limit, so one of the two sees the other),
 * then wait for core 1 to publish or withdraw the claim it holds. Returns
 * the rows CPU0 took whole bands of. A band is taken only when core 1 has
 * claimed none of its tiles. */
static unsigned int join_in_place(const struct x70_plane_bands *b, unsigned char *plane, unsigned int stride,
                                  unsigned int row_bytes, unsigned int bands, unsigned int nonce,
                                  struct x70_plane_bands_result *result)
{
    struct x70_plane_bands_counters *c = b->counters;
    const struct layout l = layout_of(b, row_bytes, 1);
    unsigned int bytes = l.rows * stride, next = bands, whole, done, start, taken;
    while (next) {
        c->limit = (next - 1) * l.strips;
        __asm__ volatile("dsb" ::: "memory");
        if (c->claimed > (next - 1) * l.strips)
            break;
        --next;
        b->rows(b->context, plane + next * bytes, l.rows, stride, next * l.rows, 0);
    }
    taken = (bands - next) * l.rows;
    next *= l.strips;
    /* Core 1 holds [0, next): published, or claimed and withdrawn at the
     * limit (claimed falls back to published). */
    FM_CaptureBandProgress(b, FM_PHASE_PUBLISH_WAIT);
    start = diagnostic_trace_tick_register;
    for (;;) {
        done = c->published;
        if (done >= next || c->claimed <= done)
            break;
        if (diagnostic_trace_tick_register - start >= BAND_TICKS) {
            result->status = 3;
            break;
        }
    }
    /* Core 1 withdraws its next claim and finishes within microseconds. */
    if (b->core1->started == nonce) {
        FM_CaptureBandProgress(b, FM_PHASE_SETTLE);
        (void)FM_CoreJobs_wait(b->core1, nonce, FM_CORE1_SETTLE_TICKS);
    }
    FM_CaptureBandProgress(b, FM_PHASE_CANCEL);
    FM_CoreJobs_cancelQuarantine(b->core1, nonce);
    done = c->published;
    if (done > next)
        done = next;
    /* Core 1 has stopped: the rest of a band it left partway, then the whole bands after it. */
    for (whole = 0; (whole + 1) * l.strips <= done; ++whole)
        ;
    result->core1_bands = whole * l.rows / b->band_rows;
    if (done < next) {
        unsigned int left = done - whole * l.strips;
        FM_CaptureBandProgress(b, FM_PHASE_LOCAL_ROWS);
        if (left) {
            b->tile(b->context, plane + whole * bytes + left * l.bytes, l.rows, stride, whole * l.rows,
                    left * l.bytes, row_bytes - left * l.bytes, 0);
            ++whole;
        }
        if (whole * l.strips < next)
            b->rows(b->context, plane + whole * bytes, (next / l.strips - whole) * l.rows, stride, whole * l.rows, 0);
    }
    return taken;
}

/* Every traversal's in-place choice. FM_PLANE_BANDS_ALTERNATE=N > 0 (timing
 * cards, N traversals a shot) alternates with the copy scheme every N
 * traversals. */
static unsigned int choose_in_place(const unsigned char *plane, unsigned int stride, unsigned int row_bytes,
                                    unsigned int height)
{
    return FM_band_choose_in_place(plane, stride, row_bytes, height, x70_plane_bands_runs,
                                   FM_PLANE_BANDS_ALTERNATE);
}

int x70_plane_bands_run(const struct x70_plane_bands *b, unsigned char *plane, unsigned int stride,
                        unsigned int row_bytes, unsigned int height, struct x70_plane_bands_result *result)
{
    struct x70_plane_bands_counters *c = b->counters;
    volatile unsigned int *record = x70_plane_bands_record[x70_plane_bands_runs % X70_PLANE_BANDS_RECORDS];
    struct band_job job;
    unsigned int bands, split, row, nonce = 0, start = diagnostic_trace_tick_register, stolen = 0;
    unsigned int in_place_run = choose_in_place(plane, stride, row_bytes, height);
    /* To the last row's last byte: from a column inside the plane, height * stride would run past its end. */
    unsigned int rectangle = height ? (height - 1u) * stride + row_bytes : 0;
    unsigned int meet = !in_place_run && b->meet && x70_plane_bands_meet_enabled();
    struct layout l;
    /* Rows on any word boundary: in the copy scheme core 1 only reads the
     * plane and every write is CPU0's through one alias, so lines shared with
     * bytes outside the rectangle stay coherent; in place needs lines that
     * hold one row's data each. */
    if (((unsigned int)plane & 3) || (stride & 3) || !b->band_rows || !row_bytes || row_bytes > stride ||
        (!in_place_run && (b->buffer_bytes < buffer_lines(b->band_rows * stride) ||
                           (((unsigned int)b->buffers[0] | (unsigned int)b->buffers[1]) & (LINE - 1)))) ||
        (tiled(b) && (b->tile_rows % b->band_rows || !b->tile_bytes || b->tile_bytes % LINE)))
        return -22;
    l = layout_of(b, row_bytes, in_place_run);
    result->core1_bands = 0;
    result->status = 1;
    result->in_place = 0;
    /* CPU0 alone while an abandoned job may still write (lib/core1-job);
     * core 1 again once it has returned from that job. */
    bands = FM_CoreJobs_quarantined(b->core1) ? 0 : height / 2 / l.rows;
    /* Read the plane fresh (a device wrote it), and leave no dirty CPU0
     * line that could reach memory under core 1's reads or writes: by line
     * over the plane (lib/caches), as are the cleans at the end. */
    if (!b->plane_ready)
        FM_Caches_transferEnclosing(plane, rectangle, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    if (bands) {
        c->published = c->copied = c->claimed = 0;
        c->limit = bands * l.strips;
        FM_Caches_transfer(b->shared, b->shared_bytes, FM_CACHES_CLEAN, FM_CACHES_NONE);
        job.bands = b;
        job.plane = plane;
        job.stride = stride;
        job.row_bytes = row_bytes;
        job.count = bands * l.strips;
        job.in_place = in_place_run;
        job.meet = meet;
        /* The pass's tables and job state in FujiMod's own memory, by line. */
        FM_Core1Caches_drop();
        FM_CaptureBandProgress(b, FM_PHASE_SUBMIT);
        nonce = FM_CoreJobs_submit(b->core1, x70_plane_bands_job, &job, sizeof job);
    }
    if (!nonce) {
        FM_CaptureBandProgress(b, FM_PHASE_LOCAL_ROWS);
        b->rows(b->context, plane, height, stride, 0, 0);
        FM_CaptureBandProgress(b, FM_PHASE_CLEAN);
        FM_Caches_transferEnclosing(plane, rectangle, FM_CACHES_CLEAN, FM_CACHES_NONE);
    } else {
        result->status = 0;
        result->in_place = in_place_run;
        FM_CaptureBandProgress(b, FM_PHASE_ROWS);
        split = bands * l.rows;
        for (row = split; row < height; row += l.rows) {
            unsigned int count = height - row < l.rows ? height - row : l.rows;
            b->rows(b->context, plane + row * stride, count, stride, row, 0);
            if (!in_place_run)
                copy(b, plane, stride, bands);
        }
        if (in_place_run)
            stolen = join_in_place(b, plane, stride, row_bytes, bands, nonce, result) / b->band_rows;
        else if (meet)
            stolen = join_met(b, plane, stride, bands, nonce, result);
        else
            join_copied(b, plane, stride, bands, nonce, result);
        FM_CaptureBandProgress(b, FM_PHASE_CLEAN);
        /* Clean CPU0's rows and drop its clean lines of core 1's, which core
         * 1's writes (or the uncached copies) made stale. */
        FM_Caches_transferEnclosing(plane, rectangle, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    }
    record[0] = result->in_place;
    record[1] = diagnostic_trace_tick_register - start;
    record[2] = result->core1_bands;
    record[3] = stolen;
    x70_plane_bands_runs = x70_plane_bands_runs + 1;
    return 0;
}
