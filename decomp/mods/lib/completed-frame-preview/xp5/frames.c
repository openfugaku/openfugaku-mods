#include <stddef.h>
#include <stdint.h>

#include "x70mod.h"
#include "fm_movie_preview.h"
#include "../include/fm_frame_preview.h"
#include "../include/fm_frame_preview_policy.h"
#include "../include/target/fm_frame_preview_hold.h"
#include "completed_frame_preview_xp5_target.generated.h"
#include "cacheable_alias.h"
#include "pool_fit.h"
#include "stop_word.h"

/* X-Processor 5 completed-frame preview on the rear LCD (X-E5 1.12 and
 * GFX100RF 1.14). The LCD shows one of the stock
 * live buffers through context 1's register 0x400. A worker on cores 1..3
 * renders the buffer on screen into one of two private frames with the
 * feature's function, and the picture load hands the newest one to the LCD
 * while F-Log2 Movie standby is on the rear LCD and the feature wants it.
 *
 * Everything the kernel keeps (thread and semaphore control blocks, stacks,
 * names) lives in one graphics pool 0 lease, never in the mod image: the SD
 * card loader's hard retreat restores the hook words without asking and the
 * image pages are later reused, so no kernel object may point into them. The
 * worker and helpers leave their loops once a hook word is stock again.
 *
 * A body's differences are its movie_preview_* target fields: the live
 * buffers, the pool lock, the frame size; a fixed source shape where the
 * register image holds the LCD's scaled size (GFX100RF); the shooting-screen
 * and record-state words where they are located; and the optional cacheable
 * alias of the source (cacheable_alias.c). */

enum {
    FRAME_COUNT = 2,
    HELPERS = 2,
    THREADS = 1 + HELPERS,
    STACK_BYTES = 0x1000,
    /* Graphics pool 0 is 10 MiB on every body read so far; checked. */
    POOL_SIZE = 10 << 20,
    WAIT_TICKS = 1,
};

#define FIELD(name) COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_##name
#define LCD_SELECTOR FIELD(LCD_SELECTOR)
#define ROOT_CELL FIELD(TRANSLATION_ROOT_CELL)
#define SOURCE_BASE FIELD(SOURCE_BASE)
#define SOURCE_STRIDE FIELD(SOURCE_STRIDE)
#define SOURCE_COUNT FIELD(SOURCE_COUNT)
#define POOL_LOCK FIELD(POOL_LOCK)
/* One private frame: the largest source the body shows, 128-byte aligned. */
#define FRAME_BYTES FIELD(FRAME_BYTES)
/* The kernel page-table pool (X-E5, X100VI, X-M5 and GFX100RF layout). */
#define PAGE_TABLE_POOL 0x108000u
#define PAGE_TABLE_POOL_END 0x508000u
/* ldr w1, [x19, #0x400]: the instruction the picture-load hook replaces. */
#define STOCK_LCD_LOAD 0xb9440261u

#define READ16(address) (*(volatile const uint16_t *)(uintptr_t)(address))
#define READ32(address) (*(volatile const uint32_t *)(uintptr_t)(address))
#define READ64(address) (*(volatile const uint64_t *)(uintptr_t)(address))
#define ACQUIRE(word) __atomic_load_n(&(word), __ATOMIC_ACQUIRE)
#define RELEASE(word, value) __atomic_store_n(&(word), (value), __ATOMIC_RELEASE)

typedef struct {
    volatile uint32_t id;
    uint8_t control[0x230 - sizeof(uint32_t)];
} thread_block;
typedef struct {
    volatile uint32_t id;
    uint8_t control[0x40 - sizeof(uint32_t)];
} semaphore_block;

/* The lease: frames first (128-byte aligned), then stacks and kernel blocks. */
struct lease {
    uint8_t frame[FRAME_COUNT][FRAME_BYTES];
    uint8_t stack[THREADS][STACK_BYTES];
    thread_block thread[THREADS];
    semaphore_block ready, done, go[HELPERS];
    char names[4][16];
};
_Static_assert(FRAME_BYTES % 128 == 0, "frame alignment");
_Static_assert(offsetof(struct lease, thread) % 16 == 0, "control block alignment");
#define LEASE_BYTES ((unsigned)((sizeof(struct lease) + 127) & ~(size_t)127))

extern const uint32_t display_frame_commit[];
extern volatile const unsigned char lcdc_context1[0x1158];
extern volatile const uint32_t ui_record_mode;
extern volatile const unsigned char graphics_pool_root[0x58];
extern volatile const unsigned char graphics_pool_extent_root[0x34];
extern volatile const uint64_t mmu_level1_table[512];
extern volatile const uint64_t mmu_level2_low_table[512];
#if defined(COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_SHOOTING_UI_MODE)
extern volatile const uint32_t ui_mode;
#endif
#if defined(COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_UI_TASK_ENTRY_OFFSET)
extern const unsigned char ui_main_task_entry[];
#endif

extern void *tx_thread_identify(void);
extern uint32_t tx_system_state(void);
extern uint32_t tx_thread_terminate(void *thread);
extern uint32_t fc_thread_create(void *thread, const char *name, void (*entry)(uint32_t),
                                 uint32_t input, void *stack, uint32_t stack_size,
                                 uint32_t priority, uint32_t threshold, uint32_t slice,
                                 uint32_t start, uint32_t control_bytes);
extern uint32_t fc_thread_exclude_cores(void *thread, uint32_t mask);
extern uint32_t fc_thread_resume(void *thread);
extern uint32_t fc_thread_delete(void *thread);
extern uint32_t fc_semaphore_create(void *semaphore, const char *name, uint32_t initial);
extern uint32_t fc_semaphore_get(void *semaphore, uint32_t wait);
extern uint32_t fc_semaphore_put(void *semaphore);
extern uint32_t fc_semaphore_delete(void *semaphore);
extern int fc_graphics_lock(unsigned lock, int wait);
extern int fc_graphics_unlock(unsigned lock);
extern uintptr_t fc_graphics_allocate(unsigned bytes, unsigned alignment, unsigned pool);
extern void fc_graphics_release(uintptr_t address);

#define IMAGE ((uintptr_t)lcdc_context1 + 0x950)

/* stop_requested and status are the loader's stop handshake (write 1, wait
 * for status 3 or 4); the rest is read back during a trial. */
X70_SHARED uint32_t FM_FramePreview_stop_requested;
X70_SHARED uint32_t FM_FramePreview_status;
X70_SHARED uint32_t FM_FramePreview_active;
X70_SHARED uint32_t FM_FramePreview_ticks;
X70_SHARED uint32_t FM_FramePreview_commits;
X70_SHARED uint32_t FM_FramePreview_frames;
X70_SHARED uint32_t FM_FramePreview_selected;
/* 1 pool lock, 2 allocation mismatch, 3 no fitting extent, 4 refused,
 * 5 worker setup, 6 a live buffer not mapped, 7 helpers missing (the worker
 * renders whole frames), 8 no lifetime hold, 9 lease not mapped. */
X70_SHARED uint32_t FM_FramePreview_reason;
X70_SHARED uint32_t FM_FramePreview_misses;
X70_SHARED uint32_t FM_FramePreview_helper_runs;
X70_SHARED uint32_t FM_FramePreview_lease;
X70_SHARED uint32_t FM_FramePreview_starts;
X70_SHARED uint32_t FM_FramePreview_drains;
/* Generic-timer ticks of the last frame's render and the largest one. */
X70_SHARED uint32_t FM_FramePreview_render_ticks;
X70_SHARED uint32_t FM_FramePreview_render_peak;

struct slot {
    uint32_t source;
    uint32_t reuse_at;   /* commit count at which a retired slot may be written; 0 free */
};

static FM_FramePreviewRender render;
static FM_FramePreviewWanted wanted;
static struct lease *lease;
static struct slot slots[FRAME_COUNT];
static int newest = -1;
/* The private frame the LCD got last, 0 after a stock picture; read without
 * the gate by a load that finds it taken, written under it. */
static uint32_t shown;
static uint32_t last_source;
static uint32_t worker_failed, ever_selected, drain_commit;
static uint32_t threads_resumed;
static uint32_t helpers_enabled, late_frames;
static uint32_t selector_gate;
static uintptr_t ui_thread;
static int hold;
static struct job {
    uint32_t source, destination, first, last, width, pitch;
    uint32_t sequence, finished;
} jobs[HELPERS];
static uint32_t job_sequence;

static int take_selector(void)
{
    uint32_t open = 0;
    return __atomic_compare_exchange_n(&selector_gate, &open, 1, 0,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static void leave_selector(void)
{
    RELEASE(selector_gate, 0);
}

/* The loader's hard retreat puts the stock instruction back. */
static int hooks_stock(void)
{
    return READ32((uintptr_t)display_frame_commit + LCD_SELECTOR) == STOCK_LCD_LOAD;
}

static uint32_t slot_address(unsigned index)
{
    return (uint32_t)(uintptr_t)lease->frame[index];
}

static uint32_t scanout_address(void)
{
    return READ32(0xff9a0400);
}

static uint32_t stock_picture(void)
{
    return READ32(IMAGE + 0x400);
}

static int stock_address(uint32_t address)
{
    return address >= SOURCE_BASE && address - SOURCE_BASE < SOURCE_COUNT * SOURCE_STRIDE &&
           (address - SOURCE_BASE) % SOURCE_STRIDE == 0;
}

/* The source's height << 16 | width. The X-E5's register image holds the
 * live buffer's own size; the GFX100RF's holds the LCD's scaled 1024 x 576,
 * so its fixed source shape is a target field. */
static uint32_t source_size(void)
{
#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_WIDTH
    return (uint32_t)FIELD(HEIGHT) << 16 | FIELD(WIDTH);
#else
    return READ32(IMAGE + 0x414);
#endif
}

static uint32_t source_pitch(void)
{
    return READ32(IMAGE + 0x40c);
}

static int geometry_ok(uint32_t size, uint32_t pitch)
{
#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_PITCH
    if (pitch != FIELD(PITCH))
        return 0;
#endif
    return FM_FramePreview_geometryFits(size, pitch, FRAME_BYTES);
}

/* A menu (X-E5) or a UI mode other than the shooting screen (GFX100RF). */
static uint32_t menu_open(void)
{
#if defined(COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_MENU_ACTIVE)
    return READ32(FIELD(MENU_ACTIVE));
#elif defined(COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_SHOOTING_UI_MODE)
    return ui_mode != FIELD(SHOOTING_UI_MODE);
#else
    return 0;
#endif
}

static uint32_t record_state(void)
{
#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_RECORD_STATE
    return READ16(FIELD(RECORD_STATE));
#else
    return FM_FRAME_PREVIEW_RECORD_STANDBY;
#endif
}

static uint32_t feature_wants(void)
{
    FM_FramePreviewWanted asked = ACQUIRE(wanted);
    return ACQUIRE(render) && asked && asked();
}

static struct FM_FramePreview_View view(void)
{
    return (struct FM_FramePreview_View){
        .status = ACQUIRE(FM_FramePreview_status),
        .stop_requested = ACQUIRE(FM_FramePreview_stop_requested),
        .worker_failed = ACQUIRE(worker_failed),
        .wanted = feature_wants(),
        .record_mode = ui_record_mode,
        .panel = READ32((uintptr_t)lcdc_context1 + 0xa4),
        .profile = READ32((uintptr_t)lcdc_context1 + 0xb4),
        .geometry_ok = (uint32_t)geometry_ok(source_size(), source_pitch()),
        .live_picture = (uint32_t)stock_address(stock_picture()),
        .menu_open = menu_open(),
        .record_state = record_state(),
    };
}

/* The rear LCD's picture load (lib/movie-preview), with the stock address.
 * A load that finds the gate taken keeps the frame the LCD got last
 * (FM_FramePreview_picture); it counts no commit, so that frame cannot be
 * retired into a rewrite meanwhile. */
static uint32_t picture(uint32_t stock)
{
    if (!take_selector()) {
        struct FM_FramePreview_View now = view();
        uint32_t last = ACQUIRE(shown);
        return FM_FramePreview_picture(&now, stock, stock_address(stock), 0, 0, &last);
    }
    ++FM_FramePreview_commits;
    struct FM_FramePreview_View now = view();
    uint32_t frame = newest >= 0 ? slot_address((unsigned)newest) : 0;
    uint32_t last = shown;
    uint32_t result = FM_FramePreview_picture(&now, stock, stock_address(stock), frame, 1, &last);
    RELEASE(shown, last);
    if (result != stock) {
        ever_selected = 1;
        ++FM_FramePreview_selected;
    }
    RELEASE(FM_FramePreview_active, result != stock);
    leave_selector();
    return result;
}

static uint64_t counter(void)
{
    uint64_t value;
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(value));
    return value;
}

/* The stock tables: the root names the level 1 table, whose entry 0 is the
 * level 2 table of the low 1 GiB; every 2 MiB block of the range is a valid
 * Normal block mapped to itself. */
static int mapped(uintptr_t start, size_t bytes)
{
    if (READ64(ROOT_CELL) != (uintptr_t)mmu_level1_table ||
        mmu_level1_table[0] != ((uintptr_t)mmu_level2_low_table | 3))
        return 0;
    uintptr_t block = start & ~(uintptr_t)0x1fffff;
    for (; block < start + bytes; block += 0x200000) {
        uint64_t descriptor = mmu_level2_low_table[block >> 21];
        if ((descriptor & UINT64_C(0x0000ffffffe0041f)) == (block | 0x405))
            continue;
        /* The X-E5 pool's first 2 MiB (0x0a400000) is a level 3 table of
           4 KiB pages with the same attributes; the table lies in the
           kernel's page-table pool. */
        uintptr_t table = (uintptr_t)(descriptor & UINT64_C(0x0000fffffffff000));
        if ((descriptor & 3) != 3 || table < PAGE_TABLE_POOL || table >= PAGE_TABLE_POOL_END)
            return 0;
        uintptr_t first = start > block ? start & ~(uintptr_t)0xfff : block;
        uintptr_t end = start + bytes < block + 0x200000 ? start + bytes : block + 0x200000;
        for (uintptr_t page = first; page < end; page += 0x1000) {
            uint64_t entry = READ64(table + ((page - block) >> 12) * 8);
            if ((entry & UINT64_C(0x0000fffffffff41f)) != (page | 0x407))
                return 0;
        }
    }
    return 1;
}

/* The free extent fc_graphics_allocate will hand out, checked against the
 * pool's own description before anything is allocated (pool_fit.c). */
static uintptr_t fitting_block(void)
{
    return FM_FramePreviewXp5_fittingBlock((uintptr_t)graphics_pool_root,
                                           (uintptr_t)graphics_pool_extent_root, POOL_SIZE,
                                           LEASE_BYTES);
}

static void render_band(const struct job *job)
{
    uint32_t offset = job->first * job->pitch;
    const uint8_t *source = (const uint8_t *)(uintptr_t)(job->source + offset);
    uint8_t *destination = (uint8_t *)(uintptr_t)(job->destination + offset);
    unsigned rows = job->last - job->first;
    FM_FramePreviewRender draw = ACQUIRE(render);
    if (!FM_FramePreviewXp5_aliasRender(draw, source, destination, job->width, rows, job->pitch))
        draw(source, destination, job->width, rows, job->pitch);
}

static int keep_running(void)
{
    return !ACQUIRE(FM_FramePreview_stop_requested) && !hooks_stock();
}

static void helper_worker(uint32_t index)
{
    struct job *job = &jobs[index];
    while (keep_running()) {
        uint32_t status = fc_semaphore_get(&lease->go[index], WAIT_TICKS);
        if (!status) {
            __atomic_fetch_add(&FM_FramePreview_helper_runs, 1, __ATOMIC_RELAXED);
            uint32_t sequence = ACQUIRE(job->sequence);
            render_band(job);
            __asm__ volatile("dsb sy" ::: "memory");
            RELEASE(job->finished, sequence);
            fc_semaphore_put(&lease->done);
        } else if (status != 0xd) {
            RELEASE(worker_failed, 1);
            break;
        }
    }
}

/* One frame across the worker and the helpers; 0 if a band did not finish. */
static int render_bands(uint32_t source, uint32_t destination, uint32_t width,
                        uint32_t height, uint32_t pitch)
{
    const unsigned band = height / THREADS;
    struct job own = {source, destination, 0, height, width, pitch, 0, 0};
    if (!ACQUIRE(helpers_enabled)) {
        render_band(&own);
        return 1;
    }
    uint32_t sequence = ++job_sequence;
    for (unsigned i = 0; i < HELPERS; ++i) {
        jobs[i].source = source;
        jobs[i].destination = destination;
        jobs[i].width = width;
        jobs[i].pitch = pitch;
        jobs[i].first = band * (i + 1);
        jobs[i].last = i + 1 == HELPERS ? height : band * (i + 2);
        RELEASE(jobs[i].sequence, sequence);
        fc_semaphore_put(&lease->go[i]);
    }
    own.last = band;
    render_band(&own);
    for (unsigned tries = 0; tries < 10; ++tries) {
        unsigned done = 0;
        for (unsigned i = 0; i < HELPERS; ++i)
            done += ACQUIRE(jobs[i].finished) == sequence;
        if (done == HELPERS) {
            late_frames = 0;
            return 1;
        }
        if (!keep_running() || ACQUIRE(worker_failed))
            break;
        uint32_t status = fc_semaphore_get(&lease->done, WAIT_TICKS);
        if (status && status != 0xd) {
            RELEASE(worker_failed, 1);
            break;
        }
    }
    ++FM_FramePreview_misses;
    if (++late_frames >= 3)
        RELEASE(helpers_enabled, 0);
    return 0;
}

/* The only writer of private frames; the render runs outside the gate into
 * a slot that is neither published nor possibly still latched by the LCD. */
static void prepare_frame(void)
{
    if (!take_selector())
        return;
    struct FM_FramePreview_View now = view();
    uint32_t source = stock_picture();
    uint32_t size = source_size(), pitch = source_pitch();
    uint32_t commits = FM_FramePreview_commits;
    uint32_t scan = scanout_address();
    unsigned target = FRAME_COUNT;
    int show = FM_FramePreview_show(&now);
    if (!show && newest >= 0) {
        slots[newest].reuse_at = commits + 3;
        newest = -1;
    }
    if (show && source != last_source) {
        for (unsigned i = 0; i < FRAME_COUNT; ++i) {
            if ((int)i == newest || slot_address(i) == scan)
                continue;
            if (slots[i].reuse_at && (int32_t)(commits - slots[i].reuse_at) < 0)
                continue;
            target = i;
            break;
        }
    }
    leave_selector();
    if (target == FRAME_COUNT)
        return;

    uint32_t destination = slot_address(target);
    __asm__ volatile("dmb ish" ::: "memory");
    uint64_t begin = counter();
    if (!render_bands(source, destination, size & 0xffffu, size >> 16, pitch))
        return;
    __asm__ volatile("dsb sy" ::: "memory");
    uint32_t spent = (uint32_t)(counter() - begin);
    FM_FramePreview_render_ticks = spent;
    if (spent > FM_FramePreview_render_peak)
        FM_FramePreview_render_peak = spent;

    if (!take_selector())
        return;
    /* A source the LCD has moved two or more buffers past may already be
       rewritten by the stock producer: drop that frame. */
    uint32_t latest = stock_picture();
    uint32_t step = ((latest - source) / SOURCE_STRIDE) % SOURCE_COUNT;
    now = view();
    if (FM_FramePreview_show(&now) && step <= 1 && scanout_address() != destination &&
        source_size() == size && source_pitch() == pitch) {
        if (newest >= 0)
            slots[newest].reuse_at = FM_FramePreview_commits + 3;
        slots[target] = (struct slot){.source = source, .reuse_at = 0};
        newest = (int)target;
        last_source = source;
        ++FM_FramePreview_frames;
    }
    leave_selector();
}

static void frame_worker(uint32_t unused)
{
    (void)unused;
    while (keep_running()) {
        struct FM_FramePreview_View now = view();
        if (FM_FramePreview_show(&now))
            prepare_frame();
        uint32_t status = fc_semaphore_get(&lease->ready, WAIT_TICKS);
        if (status && status != 0xd) {
            RELEASE(worker_failed, 1);
            break;
        }
    }
}

static int retreat(void);

static void copy_name(char *out, const char *text)
{
    unsigned i = 0;
    for (; text[i] && i < 15; ++i)
        out[i] = text[i];
    out[i] = 0;
}

static void start_preview(void)
{
    hold = FM_FramePreviewXp5_holdTake(retreat);
    if (!hold) {
        FM_FramePreview_reason = 8;
        return;
    }
    if (fc_graphics_lock(POOL_LOCK, 0)) {
        FM_FramePreview_reason = 1;
        FM_FramePreviewXp5_holdRelease();
        hold = 0;
        return;
    }
    uintptr_t candidate = fitting_block();
    int usable = candidate && mapped(candidate, LEASE_BYTES);
    uintptr_t address = usable ? fc_graphics_allocate(LEASE_BYTES, 0xffffff80u, 0) : 0;
    int unlocked = fc_graphics_unlock(POOL_LOCK);
    if (unlocked || (address && address != candidate)) {
        FM_FramePreview_reason = 2;
        RELEASE(FM_FramePreview_status, FM_FramePreview_FAULT);
        return;
    }
    if (!address) {
        /* 3 no fitting extent, 9 not mapped as expected, 4 refused. */
        FM_FramePreview_reason = !candidate ? 3 : !usable ? 9 : 4;
        FM_FramePreviewXp5_holdRelease();
        hold = 0;
        return;
    }
    lease = (struct lease *)address;
    FM_FramePreview_lease = (uint32_t)address;
    for (unsigned i = 0; i < THREADS; ++i)
        lease->thread[i].id = 0;
    lease->ready.id = lease->done.id = 0;
    for (unsigned i = 0; i < HELPERS; ++i)
        lease->go[i].id = 0;
    copy_name(lease->names[0], "frame-preview");
    copy_name(lease->names[1], "fp-ready");
    copy_name(lease->names[2], "fp-band");
    copy_name(lease->names[3], "fp-go");
    newest = -1;
    RELEASE(shown, 0);
    last_source = 0;
    ever_selected = drain_commit = 0;
    for (unsigned i = 0; i < FRAME_COUNT; ++i)
        slots[i] = (struct slot){0, 0};
    FM_FramePreviewXp5_aliasMap();
    ++FM_FramePreview_starts;
    RELEASE(FM_FramePreview_status, FM_FramePreview_RUNNING);
    if (fc_semaphore_create(&lease->ready, lease->names[1], 0) ||
        fc_thread_create(&lease->thread[0], lease->names[0], frame_worker, 0,
                         lease->stack[0], STACK_BYTES, 8, 8, 0, 0, 0x158) ||
        fc_thread_exclude_cores(&lease->thread[0], 1) || fc_thread_resume(&lease->thread[0])) {
        FM_FramePreview_reason = 5;
        RELEASE(worker_failed, 1);
        RELEASE(FM_FramePreview_status, FM_FramePreview_DRAINING);
        return;
    }
    threads_resumed = 1;
    if (!fc_semaphore_create(&lease->done, lease->names[1], 0)) {
        unsigned started = 0;
        for (unsigned i = 0; i < HELPERS; ++i) {
            if (fc_semaphore_create(&lease->go[i], lease->names[3], 0) ||
                fc_thread_create(&lease->thread[1 + i], lease->names[2], helper_worker, i,
                                 lease->stack[1 + i], STACK_BYTES, 8, 8, 0, 0, 0x158) ||
                fc_thread_exclude_cores(&lease->thread[1 + i], 1) ||
                fc_thread_resume(&lease->thread[1 + i]))
                break;
            threads_resumed = 2 + i;
            ++started;
        }
        RELEASE(helpers_enabled, started == HELPERS);
        FM_FramePreview_reason = started == HELPERS ? 0 : 7;
    } else {
        FM_FramePreview_reason = 7;
    }
}

/* One drain step on the UI task; 1 once the lease is released. */
static int drain_step(void)
{
    if (ACQUIRE(FM_FramePreview_status) != FM_FramePreview_DRAINING) {
        RELEASE(FM_FramePreview_status, FM_FramePreview_DRAINING);
        ++FM_FramePreview_drains;
    }
    if (!take_selector())
        return 0;
    RELEASE(FM_FramePreview_active, 0);
    newest = -1;
    /* No load hands over a frame from here on: the lease may go. */
    RELEASE(shown, 0);
    uint32_t commits = FM_FramePreview_commits;
    leave_selector();
    if (!lease)
        return 1;
    /* The worker loops end on stop_requested; a drain for the feature's
       let-go asks the same way and clears the word again once the threads
       are gone. */
    FM_FramePreviewXp5_stopRaise(&FM_FramePreview_stop_requested, 2u);
    for (unsigned i = 0; i < THREADS; ++i) {
        thread_block *thread = &lease->thread[i];
        if (thread->id && ((threads_resumed <= i && tx_thread_terminate(thread)) ||
                           fc_thread_delete(thread)))
            return 0;
    }
    if (lease->ready.id && fc_semaphore_delete(&lease->ready))
        return 0;
    if (lease->done.id && fc_semaphore_delete(&lease->done))
        return 0;
    for (unsigned i = 0; i < HELPERS; ++i)
        if (lease->go[i].id && fc_semaphore_delete(&lease->go[i]))
            return 0;
    /* No thread reads through the alias any more. */
    FM_FramePreviewXp5_aliasUnmap();
    /* Keep the frames until the LCD has latched another picture (a live
       buffer, or playback's own) three commits after the last selection. */
    if (ever_selected) {
        uint32_t scan = scanout_address();
        if (!drain_commit)
            drain_commit = commits + 3;
        if ((int32_t)(commits - drain_commit) < 0 ||
            (scan >= slot_address(0) && scan < slot_address(0) + FRAME_COUNT * FRAME_BYTES))
            return 0;
    }
    fc_graphics_release((uintptr_t)lease);
    lease = 0;
    FM_FramePreview_lease = 0;
    threads_resumed = 0;
    RELEASE(helpers_enabled, 0);
    FM_FramePreviewXp5_stopLower(&FM_FramePreview_stop_requested, 2u);
    return 1;
}

static void finish_drain(void)
{
    struct FM_FramePreview_View now = view();
    uint32_t after = FM_FramePreview_afterDrain(&now);
    RELEASE(worker_failed, 0);
    if (hold) {
        FM_FramePreviewXp5_holdRelease();
        hold = 0;
    }
    RELEASE(FM_FramePreview_status, after);
}

/* The retreat's stop (include/target/fm_frame_preview_hold.h): the loader asks
 * on the UI task, inside its receive, from the guard's soft limit on. 1 (busy)
 * until the lease is free; after 0 the hold is gone. */
static int retreat(void)
{
    FM_FramePreviewXp5_stopRaise(&FM_FramePreview_stop_requested, 1u);
    unsigned status = ACQUIRE(FM_FramePreview_status);
    if (status == FM_FramePreview_IDLE || status == FM_FramePreview_DRAINED ||
        status == FM_FramePreview_FAULT) {
        if (status == FM_FramePreview_IDLE)
            RELEASE(FM_FramePreview_status, FM_FramePreview_DRAINED);
        return 0;
    }
    if (!drain_step())
        return 1;
    RELEASE(FM_FramePreview_status, FM_FramePreview_DRAINED);
    hold = 0;
    return 0;
}

/* The tick runs only on the UI task's receive; check thread context and room
 * on the latched task's stack before starting or stopping threads there.
 * Where the UI task's entry is located (GFX100RF), the first task must be it,
 * on core 0; the control block offset is the X-H2S ThreadX build's. */
static int qualified_ui_task(void)
{
    uintptr_t sp;
    __asm__ volatile("mov %0, sp" : "=r"(sp));
#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_UI_TASK_ENTRY_OFFSET
    uint64_t core;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(core));
    if (core & 0xffffff)
        return 0;
#endif
    if (tx_system_state())
        return 0;
    uintptr_t tcb = (uintptr_t)tx_thread_identify();
    if (!tcb)
        return 0;
    if (!ui_thread) {
#ifdef COMPLETED_FRAME_PREVIEW_XP5_MOVIE_PREVIEW_UI_TASK_ENTRY_OFFSET
        if (READ64(tcb + FIELD(UI_TASK_ENTRY_OFFSET)) != (uintptr_t)ui_main_task_entry)
            return 0;
#endif
        ui_thread = tcb;
    }
    if (tcb != ui_thread)
        return 0;
    uintptr_t stack = READ64(tcb + 0x10);
    uint32_t size = READ32(tcb + 0x20);
    return sp >= stack && sp - stack >= 0x2000 && sp - stack <= size;
}

static void tick(void)
{
    ++FM_FramePreview_ticks;
    struct FM_FramePreview_View now = view();
    enum FM_FramePreview_Action action = FM_FramePreview_tickAction(&now);
    if (action == FM_FramePreview_NOTHING || !qualified_ui_task())
        return;
    if (action == FM_FramePreview_FINISH) {
        RELEASE(FM_FramePreview_status, FM_FramePreview_DRAINED);
    } else if (action == FM_FramePreview_START) {
        for (unsigned i = 0; i < SOURCE_COUNT; ++i) {
            if (!mapped(SOURCE_BASE + i * SOURCE_STRIDE, FRAME_BYTES)) {
                FM_FramePreview_reason = 6;
                return;
            }
        }
        start_preview();
    } else if (drain_step()) {
        finish_drain();
    }
}

void FM_FramePreview_attach(FM_FramePreviewRender draw, FM_FramePreviewWanted want)
{
    RELEASE(wanted, want);
    RELEASE(render, draw);
    FM_MoviePreview_attach(picture, tick);
}
