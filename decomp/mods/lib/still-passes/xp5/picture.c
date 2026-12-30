#include "dispatch.h"
#include "fm_jpeg_window.h"
#include "fm_still_jpeg.h"
#include "api.h"
#include "fm_still_pages.h"
#include "fm_still_capture_chain.h"
#include "../include/fm_still_encoder_events.h"
#include "../include/fm_still_run_events.h"
#include "fm_still_xp5_trace.h"
#include "fm_still_xp5_workspace.h"
#include "still_passes_xp5_target.generated.h"
#include "fm_caches.h"
#include "../include/fm_still_running.h"
#include "x70mod.h"

#define ROWS_PER_BAND 32u
/* Work between two sleeps of one stock tick (10 ms). */
#define WORK_SLICE_MS 100u

typedef struct {
    FM_StillXP5Frame frame;
    uint64_t start, budget;
    FM_StillXP5Share share;
    void *scratch;
    uint8_t *slots[FM_STILL_MAX_SCRATCH];
    size_t slot_stride[FM_STILL_MAX_SCRATCH];
    bool committed;
} FM_StillXP5Picture;

volatile unsigned int x70_still_passes_running;
static FM_StillXP5Picture picture;
static FM_StillEntry entries[32];
static FM_StillXP5Counts counts;
static unsigned int busy;
static bool registered;

/* Visible in the linked image for post-capture diagnostics. */
volatile FM_StillXP5Trace still_xp5_trace;

enum { JPEG_ENCODER = 0 };

static unsigned int trace_busy;
static uint32_t calls;

static void record_call(unsigned int site, const void *context, const FM_StillXP5Frame *frame,
                        FM_StillXP5Qualification verdict)
{
    struct FM_StillEncoderCalled call = {
        .site = site, .verdict = verdict, .context = (uintptr_t)context,
        .plane = frame->plane, .second_plane = frame->second_plane,
        .bytes = frame->bytes, .width_bytes = frame->width_bytes, .height = frame->height,
        .stride = frame->stride, .flags = frame->flags,
        .primary_selector = frame->primary_selector, .secondary_selector = frame->secondary_selector,
        .heif_output = frame->heif_output,
    };
    if (context)
        call.heif_output = *(const uint32_t *)((const uint8_t *)context + STILL_PASSES_XP5_HEIF_OUTPUT_OFFSET);
    /* Keep the calls ordered across rec tasks, with no same-core preemption
     * while holding the lock. */
    unsigned long irq;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #15" : "=r"(irq) : : "memory");
    while (__atomic_exchange_n(&trace_busy, 1, __ATOMIC_ACQUIRE))
        __asm__ volatile("yield");
    call.sequence = ++calls;
    FM_StillEncoderCalled_emit(&call);
    __atomic_store_n(&trace_busy, 0, __ATOMIC_RELEASE);
    __asm__ volatile("msr daif, %0" : : "r"(irq) : "memory");
}

static void trace_increment(volatile uint32_t *counter)
{
    __atomic_fetch_add(counter, 1, __ATOMIC_RELAXED);
}

FM_EVENT_DEFINE(FM_StillEncoderCalled);
FM_EVENT_DEFINE(FM_StillXP5RegisterPasses);
FM_EVENT_DEFINE(FM_StillRunStarting);
FM_EVENT_DEFINE(FM_StillRunFinished);

__attribute__((noinline)) uint64_t FM_StillXP5Frequency(void)
{
    uint64_t hz;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    return FM_StillXP5ResolveFrequency(hz);
}

__attribute__((noinline)) uint64_t FM_StillXP5Ticks(void)
{
    uint64_t value;
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(value) : : "memory");
    return value;
}

static void record_run_ticks(uint64_t elapsed)
{
    const uint32_t value = elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;
    still_xp5_trace.last_run_ticks = value;
    if (value > still_xp5_trace.max_run_ticks)
        still_xp5_trace.max_run_ticks = value;
}

#if STILL_PASSES_XP5_RUN_CORES
/* Stock's core mask of the encoder task while a run has it on another core. */
static unsigned int stock_cores;

/* Move the running task to the cores of STILL_PASSES_XP5_RUN_CORES: on the X-E5 core
 * 2, which stock keeps for Linux. Linux starts with the first Wi-Fi connection
 * and may then hold the core, so the run stays with stock's once it is active.
 * Its task is created at priority 10 and cannot take the core from a run (6). */
static void leave_core(void)
{
    unsigned int cores;
    if (linux_active_query() || rtos_kernel_task_affinity_get(0, &cores) ||
        stock_task_set_cores(0, STILL_PASSES_XP5_RUN_CORES))
        return;
    stock_cores = cores;
}

static void return_to_core(void)
{
    if (stock_cores)
        (void)stock_task_set_cores(0, stock_cores);
    stock_cores = 0;
}
#else
enum { stock_cores = 0 };
static void leave_core(void) {}
static void return_to_core(void) {}
#endif

/* Let the camera's other tasks of this core run (FM_StillXP5Share). */
static void give_way(FM_StillXP5Picture *p)
{
    if (stock_cores) /* alone on its core */
        return;
    _txe_thread_relinquish();
    const uint64_t now = FM_StillXP5Ticks();
    if (!FM_StillXP5ShareDue(&p->share, now))
        return;
    (void)tx_thread_sleep(1);
    FM_StillXP5ShareResume(&p->share, now, FM_StillXP5Ticks());
}

static bool checkpoint(void *self)
{
    FM_StillXP5Picture *p = self;
    give_way(p);
    /* A deadline can decline read-only work. Once a writable view is
     * exposed, complete the in-place pass before returning to stock. */
    if (FM_StillXP5MayGoOn(&p->share, p->start, FM_StillXP5Ticks(), p->budget, p->committed))
        return true;
    trace_increment(&still_xp5_trace.timeouts);
    return false;
}

static void *allocate_aligned(size_t bytes, size_t alignment, void **allocation)
{
    if (bytes > STILL_PASSES_XP5_MAX_WORKSPACE || alignment > STILL_PASSES_XP5_MAX_WORKSPACE - bytes)
        return NULL;
    *allocation = malloc(bytes + alignment - 1);
    if (!*allocation)
        return NULL;
    return (void *)(((uintptr_t)*allocation + alignment - 1) & ~(uintptr_t)(alignment - 1));
}

static void *allocate_state(void *self, size_t bytes, size_t alignment)
{
    (void)self;
    if (alignment < _Alignof(void *))
        alignment = _Alignof(void *);
    if (alignment > STILL_PASSES_XP5_MAX_WORKSPACE || bytes > STILL_PASSES_XP5_MAX_WORKSPACE - alignment)
        return NULL;
    void *allocation;
    void **state = allocate_aligned(bytes + alignment, alignment, &allocation);
    if (!state)
        return NULL;
    state += alignment / sizeof(*state);
    state[-1] = allocation;
    return state;
}

static void release_state(void *self, void *state)
{
    (void)self;
    free(((void **)state)[-1]);
}

static void *reserve_scratch(void *self, const FM_StillScratchSpec *spec, const size_t *bytes,
                             size_t count, size_t bands)
{
    FM_StillXP5Picture *p = self;
    size_t offsets[FM_STILL_MAX_SCRATCH];
    size_t total = 0, max_alignment = 1;
    for (size_t i = 0; i < count; ++i) {
        size_t alignment = spec[i].alignment;
        if (alignment > STILL_PASSES_XP5_MAX_WORKSPACE || bytes[i] > STILL_PASSES_XP5_MAX_WORKSPACE)
            return NULL;
        size_t mask = alignment - 1;
        size_t copies = spec[i].per_band ? bands : 1;
        offsets[i] = (total + mask) & ~mask;
        size_t stride = (bytes[i] + mask) & ~mask;
        if (offsets[i] > STILL_PASSES_XP5_MAX_WORKSPACE ||
            stride > (STILL_PASSES_XP5_MAX_WORKSPACE - offsets[i]) / copies)
            return NULL;
        p->slot_stride[i] = stride;
        total = offsets[i] + stride * copies;
        if (alignment > max_alignment)
            max_alignment = alignment;
    }

    uint8_t *base = allocate_aligned(total, max_alignment, &p->scratch);
    still_xp5_trace.after_lease = FM_StillXP5Ticks();
    if (!base)
        return NULL;
    for (size_t i = 0; i < count; ++i)
        p->slots[i] = bytes[i] ? base + offsets[i] : NULL;
    return p;
}

static void *scratch_slot(void *self, void *lease, size_t index, size_t band)
{
    (void)self;
    FM_StillXP5Picture *p = lease;
    return p->slots[index] + band * p->slot_stride[index];
}

static void release_scratch(void *self, void *lease, FM_StillOutcome outcome)
{
    (void)self;
    (void)outcome;
    FM_StillXP5Picture *p = lease;
    free(p->scratch);
    p->scratch = NULL;
}

static uint32_t band_rows(void *self, const FM_StillDescription *description)
{
    (void)self;
    (void)description;
    return ROWS_PER_BAND;
}

static bool walk(void *self, size_t bands, FM_StillWorkFn work, void *context)
{
    for (size_t band = 0; band < bands; ++band) {
        if (!checkpoint(self) || !work(context, band))
            return false;
    }
    return true;
}

static uint32_t next_frontier(void *self, uint32_t previous, uint32_t height)
{
    (void)self;
    uint32_t remaining = height - previous;
    return previous + (remaining < ROWS_PER_BAND ? remaining : ROWS_PER_BAND);
}

static bool begin(void *self, FM_StillAccess access, bool accepts_native_packing)
{
    (void)accepts_native_packing;
    return access != FM_STILL_READ_ORIGINAL && checkpoint(self);
}

static uint8_t *rows(const FM_StillXP5Frame *frame, FM_StillRect rect)
{
    return (uint8_t *)frame->plane + (size_t)rect.y * frame->stride;
}

static bool open_view(void *self, size_t band, FM_StillReadView *read, FM_StillWriteView *write)
{
    FM_StillXP5Picture *p = self;
    (void)band;
    if (read) {
        read->pixels = rows(&p->frame, read->rect);
        read->stride = p->frame.stride;
        read->packing = (FM_StillPacking){0, 1, 2, 3};
    }
    if (write) {
        write->pixels = rows(&p->frame, write->rect);
        write->stride = p->frame.stride;
        write->packing = (FM_StillPacking){0, 1, 2, 3};
        if (!p->committed) {
            p->committed = true;
            still_xp5_trace.before_write = FM_StillXP5Ticks();
        }
    }
    return true;
}

static bool close_view(void *self, size_t band, const FM_StillWriteView *written)
{
    (void)self;
    (void)band;
    (void)written;
    return true;
}

static bool end(void *self, bool completed)
{
    return completed && checkpoint(self);
}

static const FM_StillProvider provider = {
    .allocate_state = allocate_state,
    .release_state = release_state,
    .reserve_scratch = reserve_scratch,
    .scratch_slot = scratch_slot,
    .release_scratch = release_scratch,
    .band_rows = band_rows,
    .walk = walk,
    .checkpoint = checkpoint,
    .next_frontier = next_frontier,
    .begin = begin,
    .open = open_view,
    .close = close_view,
    .end = end,
    .gather = FM_StillGather,
};

static FM_StillChain chain = {
    .provider = &provider, .self = &picture, .entries = entries,
    .capacity = sizeof(entries) / sizeof(entries[0]),
};

const FM_StillXP5Layout FM_StillXP5LayoutLimits = {
    .window_start = STILL_PASSES_XP5_REMAP_WINDOW_START,
    .second_buffer_start = STILL_PASSES_XP5_SECOND_BUFFER_START,
    .window_end = STILL_PASSES_XP5_REMAP_WINDOW_END,
    .page_size = STILL_PASSES_XP5_PLANE_PAGE_SIZE,
    .max_buffer_bytes = STILL_PASSES_XP5_MAX_BUFFER_BYTES,
};

static void make_view(const struct FM_StillXP5WindowRequest *request)
{
    struct FM_crop_rect rect = request->rect;
    FM_StillRect saved = {rect.left, rect.top, rect.width, rect.height};
    FM_StillXP5Window(&FM_StillXP5LayoutLimits, request->main, saved, request->out);
}

FM_ON(FM_StillXP5WindowRequest, make_view);

typedef int (*Remap)(unsigned int cacheable, uintptr_t base, size_t size);

uint32_t FM_StillXP5WorkspaceAttribute(uintptr_t address)
{
    unsigned long par = FM_StillXP5TranslateWritable(address);
    return (par & 1) ? 0x100u : (uint32_t)(par >> 56);
}

static bool range_has_attribute(const FM_StillXP5Mapping *mapping, uint8_t attribute)
{
    for (size_t offset = 0; offset < mapping->page_bytes; offset += FM_StillXP5LayoutLimits.page_size) {
        if (!FM_StillXP5PageHasAttribute(mapping->page_start + offset, attribute))
            return false;
    }
    return true;
}

static bool process(const FM_StillXP5Frame *frame, const FM_StillXP5Mapping *mapping, uint64_t entry,
                    const FM_StillXP5View *transform, const FM_StillFilm *film)
{
    Remap remap = (Remap)(uintptr_t)STILL_PASSES_XP5_PLANE_REMAP;
    enum { NORMAL_NC = 0x44, NORMAL_WB = 0xff };
    still_xp5_trace.entry = entry;
    still_xp5_trace.after_remap = still_xp5_trace.after_initial_clean = 0;
    still_xp5_trace.after_lease = still_xp5_trace.before_write = still_xp5_trace.after_pass = 0;
    still_xp5_trace.after_clean = still_xp5_trace.after_restore = still_xp5_trace.exit = 0;
    bool initial = range_has_attribute(mapping, NORMAL_NC);
    still_xp5_trace.after_initial_check = FM_StillXP5Ticks();
    if (!initial) {
        trace_increment(&still_xp5_trace.initial_attribute_failure);
        still_xp5_trace.exit = FM_StillXP5Ticks();
        return !transform;
    }
    /* CNTVCT_EL0 ticks follow the system counter frequency. Measure the
     * same elapsed budget across boards without changing the counter. */
    uint64_t hz = FM_StillXP5Frequency();
    picture = (FM_StillXP5Picture){
        .frame = *frame, .start = entry,
        .budget = FM_StillXP5Budget(hz, STILL_PASSES_XP5_RUN_BUDGET_MS),
        .share = {.slice = FM_StillXP5Budget(hz, WORK_SLICE_MS), .resumed = entry},
    };
    if (!checkpoint(&picture)) {
        still_xp5_trace.exit = FM_StillXP5Ticks();
        return !transform;
    }
    /* On mapper failure the stock routine calls a reporter before returning.
     * Verify the attributes before touching pixels or handing the plane back. */
    bool cached = !remap(1, mapping->page_start, mapping->page_bytes) && range_has_attribute(mapping, NORMAL_WB);
    still_xp5_trace.after_remap = FM_StillXP5Ticks();
    if (!cached) {
        trace_increment(&still_xp5_trace.remap_failure);
        remap(0, mapping->page_start, mapping->page_bytes);
        bool restored = range_has_attribute(mapping, NORMAL_NC);
        still_xp5_trace.after_restore = FM_StillXP5Ticks();
        if (!restored)
            trace_increment(&still_xp5_trace.restore_failure);
        still_xp5_trace.exit = FM_StillXP5Ticks();
        return restored && !transform;
    }

    FM_Caches_transfer((void *)mapping->page_start, mapping->page_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    still_xp5_trace.after_initial_clean = FM_StillXP5Ticks();
    const struct FM_StillRunStarting starting = {
        .pixels = (const void *)(uintptr_t)frame->plane, .width = frame->width_bytes / 2,
    };
    trace_increment(&still_xp5_trace.runs_started);
    x70_still_passes_running = 1;
    FM_StillRunStarting_emit(&starting);
    FM_StillReceipt receipt = {0};
    FM_StillResult result = FM_StillXP5Offer(&chain, &receipt, &counts, frame, film);
    /* Never pass the shorter descriptor to stock without producing its
     * pixels. Once any write starts we must finish and restore the map. */
    bool usable = result != FM_STILL_WITHHELD || !picture.committed;
    if (usable && transform) {
        usable = FM_StillXP5Transform(transform);
        if (usable)
            picture.committed = true;
    }
    uint64_t after_pass = FM_StillXP5Ticks();
    still_xp5_trace.after_pass = after_pass;
    if (picture.committed && FM_StillXP5Worked(&picture.share, entry, after_pass) >= picture.budget)
        trace_increment(&still_xp5_trace.committed_overruns);
    FM_Caches_transfer((void *)mapping->page_start, mapping->page_bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    still_xp5_trace.after_clean = FM_StillXP5Ticks();
    remap(0, mapping->page_start, mapping->page_bytes);
    record_run_ticks(FM_StillXP5Ticks() - picture.start);
    bool restored = range_has_attribute(mapping, NORMAL_NC);
    still_xp5_trace.after_restore = FM_StillXP5Ticks();
    x70_still_passes_running = 0;
    const struct FM_StillRunFinished finished = {
        .pixels = starting.pixels, .run = counts.offered,
        .completed = restored && usable && result != FM_STILL_WITHHELD,
        .burst = false, /* No continuous-drive lifetime is established on XP5. */
    };
    FM_StillRunFinished_emit(&finished);
    trace_increment(&still_xp5_trace.runs_finished);
    if (!restored)
        trace_increment(&still_xp5_trace.restore_failure);
    still_xp5_trace.exit = FM_StillXP5Ticks();
    return restored && usable;
}

static bool heif_output(const uint8_t *context)
{
    return *(const uint32_t *)(context + STILL_PASSES_XP5_HEIF_OUTPUT_OFFSET) == 1;
}

static FM_StillXP5Qualification qualify(const uint8_t *context, const FM_StillXP5Frame *frame,
                                        FM_StillXP5Mapping *mapping)
{
    FM_StillXP5Qualification verdict = FM_StillXP5Qualify(&FM_StillXP5LayoutLimits, frame, mapping);
    if (verdict == FM_STILL_XP5_QUALIFIED && heif_output(context))
        return FM_STILL_XP5_HEIF_OUTPUT;
    return verdict;
}

/* Called with the pass lock held. */
static bool run_passes(const uint8_t *context, const FM_StillXP5Frame *frame,
                       const FM_StillXP5Mapping *mapping, uint64_t entry, const FM_StillXP5View *transform)
{
    if (!registered) {
        const struct FM_StillXP5RegisterPasses event = {&chain};
        FM_StillXP5RegisterPasses_emit(&event);
        registered = true;
    }
    const FM_StillFilm film = FM_StillXP5Film(*(const uint32_t *)(context + STILL_PASSES_XP5_SHOT_FILM));
    if (transform || FM_StillXP5NeedsPlane(&chain, frame, &film)) {
        leave_core();
        /* Read the counter again: the run's budget is measured on one core. */
        bool usable = process(frame, mapping, stock_cores ? FM_StillXP5Ticks() : entry, transform, &film);
        return_to_core();
        return usable;
    }
    trace_increment(&still_xp5_trace.no_visible_pass);
    return true;
}

static bool acquire(void)
{
    if (!__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE))
        return true;
    trace_increment(&still_xp5_trace.busy);
    return false;
}

static bool offer(const uint8_t *context, const uint8_t *params, const uint8_t *descriptor,
                  uint64_t entry, FM_StillXP5View *view)
{
    const FM_StillXP5Frame frame = FM_StillXP5Decode(params, descriptor);
    FM_StillXP5Mapping mapping;
    FM_StillXP5Qualification verdict = context && params && descriptor
        ? qualify(context, &frame, &mapping) : FM_STILL_XP5_MISSING_ARGUMENTS;
    record_call(JPEG_ENCODER, context, &frame, verdict);
    trace_increment(&still_xp5_trace.qualification[verdict]);
    if (verdict != FM_STILL_XP5_QUALIFIED) {
        if (context && verdict == FM_STILL_XP5_SELECTORS && !heif_output(context))
            FM_StillXP5Preview(context, &frame, view);
        return true;
    }
    if (!acquire())
        return false;

    const FM_StillXP5Frame *input = &frame;
    if (FM_StillXP5BeginWindow(&frame, descriptor, view)) {
        mapping.crop_offset += view->frame.plane - frame.plane;
        input = &view->frame;
    }
    bool usable = run_passes(context, input, &mapping, entry, view->transform ? view : NULL);
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    return usable;
}

static int encode(void *context, const uint8_t *params, const uint8_t *descriptor,
                  void *arg3, uint32_t *status, void *arg5)
{
    trace_increment(&still_xp5_trace.hook_entries);
    FM_StillXP5View view = {0};
    if (!offer(context, params, descriptor, FM_StillXP5Ticks(), &view)) {
        if (view.frame.plane)
            FM_StillJpeg_endWindow();
        if (status)
            *status = STILL_PASSES_XP5_ENCODER_FAILURE;
        return STILL_PASSES_XP5_ENCODER_FAILURE;
    }
    const uint8_t *input = view.frame.plane ? view.descriptor : descriptor;
    int result = still_jpeg_encode_start(context, params, input, arg3, status, arg5);
    if (view.frame.plane)
        FM_StillJpeg_endWindow();
    if (view.saved)
        FM_StillXP5RestorePreview(&view);
    return result;
}
FM_HOOK_CALL(still_compress, still_jpeg_encode_start, 1, encode);
