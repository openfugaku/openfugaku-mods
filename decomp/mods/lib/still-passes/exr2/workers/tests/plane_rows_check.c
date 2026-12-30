/* The still plane's cache maintenance on CPU0, on planes with row padding.
 *
 * No walk covers a missed line any more, and the emulator's data-cache check
 * does not cover this plane, so a gap would show only on a camera. The real
 * EXR II stage runners run here (exr2/stock.c, workers/rows.c, split.c and
 * local_contrast.c, plane_bands.c) with cache maintenance and the core-1
 * handoff recorded. Checked, for every handoff to core 1: before it, CPU0
 * cleaned and invalidated every line of the plane rows core 1 is offered,
 * each with all its padding, the last row's too, and published Fujimod's own
 * memory (FM_Core1Caches_drop); and after the stage CPU0 cleaned every
 * pixel's line. No range leaves the plane's own lines, a
 * rectangle that starts partway into its rows included. The plane is never
 * touched: its addresses are the camera's. */
#include "../../stock.h"
#include "fm_look_order.h"
#include "fm_camera_state.h"
#include "fm_still_clarity.h"
#include "fm_still_plane_rows.h"
#include "x70_clarity.h"
#include "x70_effect_arena.h"
#include "x70_plane_bands.h"
#include "x70_spare_memory.h"

enum { LINE = 32, ALIAS = 1 << 30, MAX_LINES = (3264 * 9888 + 2 * LINE) / LINE };
enum { CORE1_AWAY, CORE1_HELPS };

static struct x70_still_plane plane;
static uintptr_t first_line, last_line;             /* the plane's lines, inclusive */
static unsigned char out[MAX_LINES], cleaned[MAX_LINES]; /* since the stage began: out of CPU0's cache; clean in memory */
static unsigned int core1, handoffs, ranges;
static bool own_memory_published;                     /* since the stage began or the last handoff */
static struct { unsigned int first, rows; } offered;   /* the plane rows the next handoff offers core 1 */
static struct FM_CoreJob *busy;
extern struct x70_plane_bands_counters x70_still_fused_counters;

static uintptr_t base(void)
{
    return plane.address & ~(uintptr_t)ALIAS;
}

static size_t line_of(uintptr_t address)
{
    return address / LINE - first_line;
}

int (FM_Caches_transferEnclosing)(const void *storage, unsigned int bytes, enum FM_CachesKind kind,
                                  enum FM_CachesFlags flags)
{
    uintptr_t from = (uintptr_t)storage / LINE, to = ((uintptr_t)storage + bytes - 1u) / LINE;
    assert(bytes && flags == FM_CACHES_NONE && kind != FM_CACHES_INVALIDATE);
    if (from < first_line || to > last_line) {
        fprintf(stderr, "range %#lx + %u leaves the plane at %#lx, %u rows of %u\n", (unsigned long)(uintptr_t)storage, bytes,
                (unsigned long)base(), plane.height, plane.pitch);
        abort();
    }
    memset(cleaned + (from - first_line), 1, to - from + 1u);
    if (kind == FM_CACHES_CLEAN_INVALIDATE)
        memset(out + (from - first_line), 1, to - from + 1u);
    ++ranges;
    return 1;
}

int (FM_Caches_transfer)(const void *storage, unsigned int bytes, enum FM_CachesKind kind, enum FM_CachesFlags flags)
{
    (void)storage, (void)bytes, (void)kind;    /* Fujimod's own memory */
    assert(flags == FM_CACHES_NONE);
    return 1;
}

unsigned int (FM_CoreJobs_submit)(struct FM_CoreJob *state, FM_CoreJobFunction function, void *payload, unsigned char length)
{
    (void)length;
    for (unsigned int y = offered.first; y < offered.first + offered.rows; ++y) {
        uintptr_t row = base() + (uintptr_t)y * plane.pitch;
        for (size_t line = line_of(row); line <= line_of(row + plane.pitch - 1u); ++line)
            if (!out[line]) {
                fprintf(stderr, "core 1 is offered plane row %u with byte %ld of its %u (%u pixel bytes) still in CPU0's cache\n", y,
                        (long)((first_line + line) * LINE - row), plane.pitch, 2u * plane.width);
                abort();
            }
    }
    /* Fujimod's own tables and state, which core 1 reads through pointers: once more before every handoff. */
    assert(own_memory_published);
    own_memory_published = false;
    ++handoffs;
    if (core1 == CORE1_AWAY)
        return 0;
    busy = state;
    *(unsigned int *)payload = state->live = ++state->nonce;
    if (function == x70_plane_bands_job) {     /* it runs every band it was offered */
        struct x70_plane_bands_counters *bands = &x70_still_fused_counters;
        bands->claimed = bands->published = bands->limit;
        state->done = state->nonce;
    }
    return state->nonce;
}

/* Of the other jobs core 1 took nothing before CPU0's cancel: CPU0 does the whole stage. */
int FM_CoreJobs_wait(struct FM_CoreJob *state, unsigned int nonce, unsigned int ticks) { (void)state, (void)nonce, (void)ticks; return 0; }
int FM_CoreJobs_joinWithin(struct FM_CoreJob *state, unsigned int nonce, unsigned int ticks)
{
    (void)ticks;
    assert(state == busy && nonce == state->nonce);
    return 0;
}
void FM_CoreJobs_cancelQuarantine(struct FM_CoreJob *state, unsigned int nonce) { (void)state, (void)nonce; }
int FM_CoreJobs_quarantined(struct FM_CoreJob *state) { (void)state; return 0; }
int FM_CoreJobs_claim(struct FM_CoreJob *state, unsigned int nonce) { (void)state, (void)nonce; abort(); }
int FM_CoreJobs_stillLive(struct FM_CoreJob *state, unsigned int nonce) { (void)state, (void)nonce; abort(); }
void FM_CoreJobs_finish(struct FM_CoreJob *state, unsigned int nonce) { (void)state, (void)nonce; abort(); }
void FM_Core1Caches_drop(void) { own_memory_published = true; }
void FM_cacheCopyLines(void *to, const void *from, size_t bytes) { (void)to, (void)from, (void)bytes; }
unsigned int diagnostic_trace_tick_register;
struct FM_CameraStateSnapshot FM_CameraState_read(void) { return (struct FM_CameraStateSnapshot){0}; }
int film_still_pass(unsigned int *film, unsigned int *acros, unsigned int *iso_class, unsigned int *noise_reduction)
{
    (void)film, (void)acros, (void)iso_class, (void)noise_reduction;
    return 0;
}
int film_still_color_space(unsigned int *value) { (void)value; return 0; }
int film_still_working_codes(unsigned int *value) { (void)value; return 0; }
void x70_spare_memory_release(void *storage) { (void)storage; abort(); }
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment) { (void)bytes, (void)alignment; abort(); }

static unsigned char arena[X70_EFFECT_ARENA_BYTES] __attribute__((aligned(LINE)));
void *x70_effect_arena_take(unsigned int owner, unsigned int offset, unsigned int bytes)
{
    (void)owner;
    assert(offset + bytes <= sizeof arena);
    return arena + offset;
}
void x70_effect_arena_quarantine(unsigned int owner, const void *storage, unsigned int bytes, struct FM_CoreJob *state)
{
    (void)owner, (void)storage, (void)bytes, (void)state;
    abort();
}

void x70_effect_arena_run_begins(void) {}
void x70_effect_arena_run_ended(int burst) { (void)burst; }
bool FM_StillExr2Traversal(uint32_t order, struct x70_still_fused *result) { (void)order, (void)result; return false; }
/* No band is claimed here: the submit above answers for core 1. */
unsigned int mask_interrupts(void) { abort(); }
unsigned int masked(void) { abort(); }
void restore_interrupts(unsigned int cpsr) { (void)cpsr; abort(); }

/* CLARITY's analysis reads the plane: only its geometry matters here. */
int x70_clarity_geometry(unsigned int width, unsigned int height, struct x70_clarity_shot *shot)
{
    (void)width;
    shot->shift = 5, shot->columns = 1, shot->rows = (height + 31u) / 32u;
    return 0;
}
void x70_clarity_means(const unsigned char *data, unsigned int width, unsigned int height, unsigned int stride,
                       unsigned int shift, unsigned int first, unsigned int end, unsigned short *means,
                       unsigned int *sums, unsigned int *chroma, unsigned short *terms)
{
    (void)data, (void)width, (void)height, (void)stride, (void)shift, (void)first, (void)end, (void)means, (void)sums;
    (void)chroma, (void)terms;
}
int x70_clarity_table(int value, struct x70_clarity_shot *shot) { (void)value, (void)shot; return 0; }
void x70_clarity_gray(int value, struct x70_clarity_shot *shot) { (void)value, (void)shot; }
void x70_clarity_base(const unsigned char *data, unsigned int stride, struct x70_clarity_shot *shot,
                      struct x70_clarity_scratch *scratch) { (void)data, (void)stride, (void)shot, (void)scratch; }
void x70_clarity_rows(const struct x70_clarity_shot *shot, unsigned char *rows, unsigned int count, unsigned int stride,
                      unsigned int first) { (void)shot, (void)rows, (void)count, (void)stride, (void)first; }
unsigned int x70_clarity_picture_zoom(unsigned int width, unsigned int height, unsigned int scale)
{
    (void)width, (void)height;
    return scale;
}

static void begin(FM_StillRect rect)
{
    memset(out, 0, sizeof out);
    memset(cleaned, 0, sizeof cleaned);
    offered.first = rect.y, offered.rows = rect.height;
    handoffs = ranges = 0;
    own_memory_published = false;
}

static void written_back(FM_StillRect rect)
{
    for (unsigned int y = rect.y; y < rect.y + rect.height; ++y) {
        uintptr_t row = base() + (uintptr_t)y * plane.pitch + 2u * rect.x;
        for (size_t line = line_of(row); line <= line_of(row + 2u * rect.width - 1u); ++line)
            assert(cleaned[line]);
    }
}

static bool always(void *self, const FM_StillShot *shot) { (void)self, (void)shot; return true; }
static void change(void *self, const void *state, const FM_StillWriteView *view, FM_StillScratch scratch)
{
    (void)self, (void)state, (void)scratch;
    assert((uintptr_t)view->pixels == base() + (uintptr_t)view->rect.y * plane.pitch + 2u * view->rect.x);
    /* CPU0 has written these rows. */
    for (unsigned int y = 0; y < view->rect.height; ++y) {
        uintptr_t row = (uintptr_t)view->pixels + (uintptr_t)y * plane.pitch;
        memset(cleaned + line_of(row), 0, line_of(row + 2u * view->rect.width - 1u) - line_of(row) + 1u);
    }
}

/* GRAIN EFFECT's: core 1 takes tiles of the rows, and the whole rows are still maintained. */
static FM_StillTile tile(void *self, const void *state) { (void)self, (void)state; return (FM_StillTile){16, 32}; }

static void run(const FM_StillPass *pass, const void *settings, uint32_t order)
{
    FM_StillShot shot = {.settings = settings, .origin = FM_STILL_CAPTURE, .output = FM_STILL_JPEG};
    const FM_StillFeature feature = {.pass = pass, .order = order};
    FM_StillExr2Done done;
    assert(FM_StillExr2Run(&(FM_StillExr2Offer){.feature = &feature, .plane = &plane, .shot = &shot,
                                                .use_workers = true, .uncached_alias = ALIAS}, &done));
}

static int step(void *context, unsigned int walk, unsigned int *done)
{
    const struct FM_StillSplitJob *job = context;
    *done = walk ? job->split : job->height;
    return 1;
}

static void check(FM_StillRect kept, FM_StillRect saved)
{
    static const int on = 3;
    static const FM_StillStage whole[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = change}};
    static const FM_StillStage part[] = {{.kind = FM_STILL_ROW_LOCAL, .per_pixel = true, .run.rows = change}};
    static const FM_StillStage tiled[] = {{.kind = FM_STILL_ROW_LOCAL, .run.rows = change, .tile = tile}};
    static const FM_StillPass passes[] = {{.active = always, .stages = whole, .stage_count = 1},
                                          {.active = always, .stages = part, .stage_count = 1},
                                          {.active = always, .stages = tiled, .stage_count = 1}};
    const FM_StillRect all = {0, 0, plane.width, plane.height};
    plane.kept_x = kept.x, plane.kept_y = kept.y, plane.kept_width = kept.width, plane.kept_height = kept.height;
    plane.window_x = saved.x, plane.window_y = saved.y, plane.window_width = saved.width, plane.window_height = saved.height;
    for (core1 = CORE1_AWAY; core1 <= CORE1_HELPS; ++core1) {
        /* The row stage: the whole plane, its kept part, and the whole plane in tiles. */
        for (unsigned int i = 0; i < 3; ++i) {
            begin(i == 1 ? kept : all);
            run(&passes[i], &on, FM_LOOK_COLOR);
            assert(handoffs == 1);
            written_back(i == 1 ? kept : all);
        }
        /* The split stage. */
        struct FM_StillSplitJob job = {.step = step, .split = plane.height / 2, .height = plane.height, .margin = 1};
        unsigned int core1_rows;
        job.context = &job;
        begin(all);
        unsigned int status = FM_StillRunSplitStage((unsigned char *)base(), plane.pitch, 2u * plane.width, &job, &core1_rows);
        assert(handoffs == 1 && ranges == 2 && status == (core1 == CORE1_AWAY ? 1u : 2u));
        written_back(all);
        /* CLARITY: its analysis of the saved picture, then its rows. Both handoffs need the saved rows. */
        begin(saved);
        run(&FM_StillClarityPass, &on, FM_LOOK_LOCAL_CONTRAST);
        assert(handoffs == 2);
    }
}

int main(void)
{
    static const struct { unsigned int width, height, pitch; } shapes[] = {
        {4896, 3264, 9888},   /* the X-E2S's: 96 bytes of padding a row */
        {64, 66, 192}, {64, 65, 160}, {62, 64, 128},
    };
    for (size_t s = 0; s < sizeof shapes / sizeof *shapes; ++s)
        for (unsigned int offset = 0; offset < LINE; offset += 16) {   /* RAW+JPEG's plane starts 16 bytes into a line */
            unsigned int w = shapes[s].width, h = shapes[s].height;
            plane = (struct x70_still_plane){.address = 0x46aa47c0u + offset, .width = w, .height = h,
                                             .pitch = shapes[s].pitch, .saved_scale_q12 = 4096};
            first_line = base() / LINE;
            last_line = (base() + (uintptr_t)h * plane.pitch - 1u) / LINE;
            assert(last_line - first_line < MAX_LINES);
            check((FM_StillRect){0, 0, w, h}, (FM_StillRect){0, 0, w, h});
            /* Kept and saved parts that reach the plane's last row from a column inside it. */
            check((FM_StillRect){32, 2, w - 32, h - 2}, (FM_StillRect){34, 3, w - 34, h - 3});
            check((FM_StillRect){0, 0, w - 2, h - 1}, (FM_StillRect){4, 1, w - 8, h - 3});
        }
    puts("still plane rows: every line handed to core 1 was maintained, padding included");
    return 0;
}
