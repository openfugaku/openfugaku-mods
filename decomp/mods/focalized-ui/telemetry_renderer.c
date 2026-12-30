#include "telemetry.h"
#include "focal_layer_gl.h"
#include "focal_ui.h"
#include "fm_focal_arena.h"
#include "fm_focal_host_renderer.h"
#include "fm_allocators.h"
#include "x70mod.h"

struct Focalized_ContextMemory Focalized_contextMemory;

/* Only a frame that draws and submits owns a ring record. The UI task stamps
 * each layout into `laid_out`. A draw takes the stamps of the layout it draws
 * when it claims the tree, then stages its build and workload stamps until
 * its submit commits them: the next layout can start while that draw is still
 * submitting, and must not replace the stamps of the frame in flight.
 * Prepared frames that are superseded, retained or empty never reach the
 * ring. */
static struct frame_record laid_out, staged;
#define DRAW_PHASES ((1u << FRAME_BUILD_START) | (1u << FRAME_BUILD_END) | \
    (1u << FRAME_SUBMIT) | (1u << FRAME_GPU_DONE) | (1u << FRAME_EXPORT_DONE) | (1u << FRAME_GPU_IRQ))
static X70_SHARED unsigned int rendering_frame, last_committed, presented_frame;
static X70_SHARED unsigned int output_timestamp, output_interval;
/* The GPU work of the submitted copy is still running: its IRQ and completion
 * stamps belong to rendering_frame until GPU_DONE, past the draw's return. */
static unsigned int gpu_window, draw_active, draw_built, empty_draw;
/* Set while hidden; frames are an opening until one takes input. */
static unsigned int opening_pending = 1;
static X70_SHARED struct frame_clock_sample output_clock;
/* Focal_frameWork when the previous record committed. */
static struct Focal_FrameWork work_committed;

static void stamp(struct frame_record *record, enum frame_phase phase)
{
    unsigned int timestamp;
    if (Focalized_frameTelemetry.frozen) return;
    timestamp = Focalized_telemetryReadClock(&record->clocks[phase]);
    if (record->clocks[phase].status) record->flags |= FRAME_CLOCK_ERROR;
    record->stamps[phase] = timestamp;
    record->valid |= 1u << phase;
}
static void stage_stamp(enum frame_phase phase) { stamp(&staged, phase); }
static void reset_draw_stage(void)
{
    staged.valid &= ~DRAW_PHASES;
    staged.command_words = staged.irq_count = staged.irq_status = 0;
    staged.draw_calls = staged.filled_pixels = staged.blended_pixels = 0;
    staged.texture_bytes = staged.glyph_bytes = 0;
}
static void commit_draw(void)
{
    const struct Focal_FrameWork work = Focal_frameWork;
    staged.layer_passes = work.layer_passes - work_committed.layer_passes;
    staged.table_slots = work.table_slots - work_committed.table_slots;
    staged.held_frames = work.held_frames - work_committed.held_frames;
    work_committed = work;
    rendering_frame = Focalized_telemetryCommit(&staged);
    if (rendering_frame) last_committed = rendering_frame;
}

void Focalized_telemetryResetRenderer(void)
{
    laid_out = staged = (struct frame_record){0};
    rendering_frame = last_committed = presented_frame = 0;
    gpu_window = draw_active = draw_built = empty_draw = 0;
    opening_pending = 1;
    work_committed = Focal_frameWork;
    output_timestamp = output_interval = 0;
    output_clock = (struct frame_clock_sample){0};
}

void Focalized_telemetryPrepare(void)
{
    /* A later scenario step can begin before this frame submits. */
    laid_out = (struct frame_record){.tag = Focalized_perfTag};
    if (Focalized_telemetryLayoutBegin()) opening_pending = 0;
    if (FM_GLDisplay_hidden(FM_FocalRenderer_glDisplay())) {
        laid_out.flags |= FRAME_PREWARMED;
        opening_pending = 1;
    } else if (opening_pending) {
        laid_out.flags |= FRAME_OPENING;
    }
    stamp(&laid_out, FRAME_LAYOUT_START);
}
static unsigned int saturated_count(unsigned int count)
{
    return count < FRAME_COUNT_MASK ? count : FRAME_COUNT_MASK;
}
void Focalized_telemetryTransition(void) { laid_out.flags |= FRAME_TRANSITION; }
void Focalized_telemetryVectorRasterized(void) { staged.flags |= FRAME_VECTOR_RASTERIZED; }
void Focalized_telemetryLayoutEnd(int retained, unsigned int cells,
                                unsigned int window_rows)
{
    if (retained) laid_out.flags |= FRAME_RETAINED_LAYOUT;
    laid_out.flags |= saturated_count(cells) << FRAME_CELLS_SHIFT |
        saturated_count(window_rows) << FRAME_WINDOW_ROWS_SHIFT;
    stamp(&laid_out, FRAME_LAYOUT_END);
}
/* The draw holds the tree: no layout runs, and `laid_out` is the layout it
 * draws. */
void Focalized_telemetryDrawBegin(void)
{
    staged = laid_out;
    draw_active = 1;
    draw_built = empty_draw = 0;
    rendering_frame = 0;
    gpu_window = 0;
    reset_draw_stage();
}
void Focalized_telemetryDrawEnd(void)
{
    if (!gpu_window) draw_active = 0;
}
void Focalized_telemetryBuilt(void) { draw_built = 1; }
void Focalized_telemetryBuildStart(void) { stage_stamp(FRAME_BUILD_START); }
void Focalized_telemetryBuildEnd(void) { stage_stamp(FRAME_BUILD_END); }
void Focalized_telemetryWorkload(void)
{
    if (!draw_active || Focalized_frameTelemetry.frozen) return;
    staged.draw_calls = Focal_LayerGLWorkload.draw_calls;
    staged.filled_pixels = Focal_LayerGLWorkload.filled_pixels;
    staged.blended_pixels = Focal_LayerGLWorkload.blended_pixels;
    staged.texture_bytes = Focal_LayerGLWorkload.texture_bytes;
    staged.glyph_bytes = Focal_LayerGLWorkload.glyph_bytes;
}
/* Resource submissions while a draw is open: draft fields until the commit. */
void Focalized_telemetryCommandWords(unsigned int words)
{
    if (!draw_active || Focalized_frameTelemetry.frozen) return;
    if (rendering_frame) {
        frame_telemetry_record(&Focalized_frameTelemetry, rendering_frame)->command_words += words;
        Focalized_telemetryStamp(rendering_frame, FRAME_SUBMIT);
    } else {
        staged.command_words += words;
        stage_stamp(FRAME_SUBMIT);
    }
}
void Focalized_telemetryPresented(void)
{
    struct frame_record *record;
    struct FM_AllocatorStats graphics = {0}, native = {0};
    if (FM_FocalArena_graphicsHeap())
        FM_OffsetAllocator_stats(FM_FocalArena_graphicsHeap(), &graphics);
    if (FM_FocalArena_nativeMemory())
        FM_TLSF_stats(FM_FocalArena_nativeMemory(), &native);
    Focalized_contextMemory.graphics_bytes = graphics.bytes;
    Focalized_contextMemory.graphics_used = graphics.used;
    Focalized_contextMemory.graphics_live = graphics.live_allocations;
    Focalized_contextMemory.graphics_failures = graphics.failures;
    Focalized_contextMemory.native_bytes = native.bytes;
    Focalized_contextMemory.native_used = native.used;
    Focalized_contextMemory.native_live = native.live_allocations;
    Focalized_contextMemory.native_failures = native.failures;
    /* An empty frame shows content that is already on screen: it publishes
     * nothing, and its acknowledgement consumes this one-shot marker. */
    if (empty_draw) {
        empty_draw = 0;
        return;
    }
    if (!last_committed || last_committed == presented_frame || Focalized_frameTelemetry.frozen) return;
    presented_frame = last_committed;
    record = frame_telemetry_record(&Focalized_frameTelemetry, last_committed);
    if (record->sequence == last_committed) {
        if (FM_FocalRenderer_presentedAssetsPending) record->flags |= FRAME_PRESENTED_ASSETS_PENDING;
        record->output_callback_timestamp = output_timestamp;
        record->output_callback_interval = output_interval;
        record->output_clock = output_clock;
        if (output_clock.status) record->flags |= FRAME_CLOCK_ERROR;
    }
    Focalized_telemetryStamp(last_committed, FRAME_PRESENT);
}
/* GPU status bits the copy's interrupts report (fm_gl.h LIST_IRQ, COPY_IRQ). */
#define GPU_CLEAR_STATUS (1u << 31)
#define GPU_COPY_STATUS (1u << 30)
/* A GPU interrupt during the copy belongs to the frame being copied. */
static void gpu_irq(unsigned int status)
{
    struct frame_record *record;
    if (!rendering_frame || !gpu_window || Focalized_frameTelemetry.frozen) return;
    record = frame_telemetry_record(&Focalized_frameTelemetry, rendering_frame);
    Focalized_telemetryStamp(rendering_frame, FRAME_GPU_IRQ);
    ++record->irq_count;
    record->irq_status |= status;
}
/* The export's two inner stamps split the wait between SUBMIT and GPU_DONE. */
static void export_split(enum FM_GLFrameEvent event)
{
    struct frame_clock_sample clock;
    struct frame_record *record;
    unsigned int now;
    if (!rendering_frame || !gpu_window || Focalized_frameTelemetry.frozen) return;
    now = Focalized_telemetryReadClock(&clock);
    record = frame_telemetry_record(&Focalized_frameTelemetry, rendering_frame);
    if (record->sequence != rendering_frame) return;
    if (clock.status) record->flags |= FRAME_CLOCK_ERROR;
    if (event == FM_GL_DRAWN) record->drawn_timestamp = now;
    else {
        record->resolved_timestamp = now;
        record->flags |= FRAME_EXPORT_SPLIT;
    }
}
void Focalized_telemetryGLEvent(void *context, enum FM_GLFrameEvent event)
{
    static const enum frame_phase phases[] = {FRAME_SUBMIT, FRAME_GPU_DONE, FRAME_EXPORT_DONE};
    (void)context;
    if (event == FM_GL_OUTPUT_BOUNDARY) {
        unsigned int now = Focalized_telemetryReadClock(&output_clock);
        output_interval = output_timestamp ? now - output_timestamp : 0;
        output_timestamp = now;
        frame_telemetry_boundary(&Focalized_frameTelemetry);
    } else if (event == FM_GL_EMPTY_FRAME) {
        empty_draw = 1;
    } else if (event == FM_GL_LIST_IRQ) {
        gpu_irq(GPU_CLEAR_STATUS);
    } else if (event == FM_GL_COPY_IRQ) {
        gpu_irq(GPU_COPY_STATUS);
    } else if (event == FM_GL_DRAWN || event == FM_GL_RESOLVED) {
        export_split(event);
    } else {
        /* SUBMIT is the first event of a non-empty draw that built its list. */
        if (event == FM_GL_SUBMIT && !rendering_frame && draw_active && draw_built)
            commit_draw();
        Focalized_telemetryStamp(rendering_frame, phases[event]);
        if (event == FM_GL_SUBMIT) gpu_window = 1;
        else if (event == FM_GL_GPU_DONE) {
            gpu_window = 0;
            draw_active = 0;
        }
    }
}
