#include "focal_runtime_pictures_gpu.h"

#include <string.h>
#include "fm_gles.h"
#include "fm_gpu_session.h"
#include "fm_stock_display_image.h"
#include "fm_tasks.h"
#include "focal_layer_gl.h"
#include "focal_batch_textures.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_gles.h"
#include "x70_glyphs.h"
#include "x70_vectors.h"

/* The renderer's frame setup needs about 8.4 KiB under the driver. */
#define STACK_BYTES 32768u

struct Focal_RuntimePicturesGpuState Focal_RuntimePicturesGpu_state;

/* The page shown; its batch is 0 while none is (a session opened ahead of
 * the first page, or resting between two). Written on the UI task, under
 * the session's lock whenever a session exists. */
static struct Focal_RuntimePicturesPage page;
/* The session's stack. It is the image's own: a kept session outlives the
 * page, and the page's storage goes back to the runtime with it. */
static unsigned char stack[STACK_BYTES] __attribute__((aligned(16)));
static int taken;
/* The owner lets the session outlive the page (Focal_RuntimePicturesGpu_keep). */
static int keep;
/* Where the renderer's GL objects of the session's context are: nowhere
 * yet, in the shown page's batch, or here, for the next page's batch (the
 * page's batch goes with its storage). Under the session's lock. */
enum { OBJECTS_NONE = 0, OBJECTS_BATCH, OBJECTS_KEPT };
static struct {
    int where;
    unsigned int textures[1 + X70_GLYPHS_PAGES], buffers[2];
    /* The batch's glyph textures: those that have memory, those that hold
     * their page of the cache numbered `glyph_epoch`. */
    unsigned int glyph_allocated, glyph_uploaded, glyph_epoch;
} objects;
/* The shown page's batch has no GL objects yet: its first draw gives it
 * the kept ones or makes them. Set on the UI task before the session may
 * draw the page, cleared under the session's lock. */
static volatile int bind_due;
/* The page's size, written under the session's lock. */
static unsigned int page_width, page_height;
/* Compositions in a row for an output the batch was not built for, and how
 * many the provider gets to follow a change of output. */
enum { MISMATCH_LIMIT = 30 };
static unsigned int mismatches;
/* Under the session's lock: a frame was built since the artwork's pages
 * were last looked at; the textures' names, and the generation of the page
 * each was made from (0: made from a page that tells none). */
static int artwork_stale;
/* Under the session's lock: the number of the frame last given, and of the
 * frame last drawn. A frame given is drawn once with the glyph cache, which
 * makes the textures of the pages it reads; every later composition draws
 * it from those textures, whatever the cache holds by then. */
static volatile unsigned int frame_given, frame_drawn;
static volatile int first_told;
/* The UI task: a composition is still to be asked for the frame given, a
 * pass that asks again is posted, and how often that pass found stock
 * busy. */
static int compose_wanted, compose_posted;
static unsigned int compose_passes;
static unsigned int artwork_textures[X70_VECTORS_PAGES];
static unsigned int artwork_generations[X70_VECTORS_PAGES];
/* Whose pages the textures were made from: a resting session keeps them
 * past the page that named the artwork. */
static const struct Focal_RuntimePicturesArtwork *artwork_owner;
static const struct x70_vector_atlases *artwork_atlases;

/* ---- Stock's composing task, the context current ------------------------ */

static void artwork_forget(int delete_textures)
{
    const struct x70_vector_atlases *atlases = artwork_atlases;
    unsigned int index;
    for (index = 0; index < X70_VECTORS_PAGES; ++index) {
        if (!artwork_textures[index])
            continue;
        if (delete_textures)
            gles_delete_textures(1, &artwork_textures[index]);
        artwork_textures[index] = 0;
        artwork_generations[index] = 0;
        if (artwork_owner && artwork_owner->textured && x70_vector_atlas(atlases, index))
            artwork_owner->textured(x70_vector_atlas(atlases, index), index, 0);
    }
    artwork_owner = 0;
    artwork_atlases = 0;
}

/* Make the artwork's pages textures, as the renderer makes the glyph
 * pages: alpha bytes, sampled at their texels. A page whose bytes are those
 * its texture was made from (its generation says) is not sent again. */
static int artwork_upload(void)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    const struct x70_vector_atlases *atlases = page.atlases ? *page.atlases : 0;
    unsigned int index;
    artwork_stale = 0;
    /* Textures a session rested with are another artwork's: they go. */
    if (artwork_owner && (artwork_owner != page.artwork || artwork_atlases != atlases))
        artwork_forget(1);
    if (!atlases || !page.artwork || !page.artwork->textured)
        return 0;
    artwork_owner = page.artwork;
    artwork_atlases = atlases;
    for (index = 0; index < X70_VECTORS_PAGES; ++index) {
        const struct x70_vectors *cache = x70_vector_atlas(atlases, index);
        const unsigned char *pixels = cache ? page.artwork->pixels(cache, index) : 0;
        const int size = (int)Focal_Batch_textureSize(FOCAL_LAYER_GL_VECTOR_TEXTURE + index, atlases);
        const unsigned int generation =
            cache && page.artwork->generation ? page.artwork->generation(cache, index) : 0;
        if (!pixels || size <= 0)
            continue;
        if (artwork_textures[index] && generation && generation == artwork_generations[index]) {
            ++state->artwork_kept;
            continue;
        }
        if (!artwork_textures[index]) {
            gles_gen_textures(1, &artwork_textures[index]);
            if (!artwork_textures[index])
                return -1;
        }
        gles_active_texture(GL_TEXTURE0);
        gles_bind_texture(GL_TEXTURE_2D, artwork_textures[index]);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gles_pixel_store(GL_UNPACK_ALIGNMENT, 1);
        gles_tex_image2d(GL_TEXTURE_2D, 0, GL_ALPHA, size, size, 0, GL_ALPHA, GL_UNSIGNED_BYTE, pixels);
        page.artwork->textured(cache, index, artwork_textures[index]);
        artwork_generations[index] = generation;
        ++state->artwork_uploads;
    }
    return 0;
}

static int client_open(void *self)
{
    (void)self;
    ++Focal_RuntimePicturesGpu_state.opens;
    objects.where = OBJECTS_NONE;
    return 0;
}

/* The shown page's batch gets the renderer's GL objects before its first
 * draw: those a resting session kept for it, or new ones. */
static int objects_bind(void)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    struct Focal_LayerGL *batch = page.batch;
    unsigned int index;
    if (objects.where == OBJECTS_KEPT && batch->textures[0] && batch->textures[0] == objects.textures[0] &&
        batch->buffers[0] == objects.buffers[0] && page.glyph_epoch == objects.glyph_epoch) {
        /* The batch that rested with the session (the app stayed mounted):
         * it names these objects still, and what it sent them stands. */
        ++state->adoptions;
        ++state->same_batch;
    } else if (objects.where == OBJECTS_KEPT) {
        for (index = 0; index < 1 + X70_GLYPHS_PAGES; ++index) batch->textures[index] = objects.textures[index];
        batch->buffers[0] = objects.buffers[0];
        batch->buffers[1] = objects.buffers[1];
        batch->glyph_allocated = objects.glyph_allocated;
        /* The glyph textures hold the cache's pages while the cache is the
         * one they were made from (the renderer sends what the cache marked
         * changed since); another cache is sent whole. The shape atlas's
         * cells are this batch's own packing: the renderer sends each. */
        batch->glyph_uploaded = page.glyph_epoch && page.glyph_epoch == objects.glyph_epoch
            ? objects.glyph_uploaded : 0;
        batch->shapes_uploaded = 0;
        ++state->adoptions;
    } else {
        /* Creating the GL objects stages the index buffer in the batch's
         * vertex array and clears it, and the batch is built by now: keep
         * its quads in the strip paint buffer meanwhile. */
        if (page.scratch_bytes < sizeof batch->vertices)
            return -1;
        memcpy(page.scratch, batch->vertices, sizeof batch->vertices);
        if (Focal_LayerGL_create(batch))
            return -2;
        memcpy(batch->vertices, page.scratch, sizeof batch->vertices);
        ++state->creations;
    }
    objects.where = OBJECTS_BATCH;
    artwork_stale = 1;
    return 0;
}

static int client_draw(void *self, const struct FM_GpuFrame *frame)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    struct Focal_LayerGL *batch = page.batch;
    int scaled;
    unsigned int built_width, built_height;
    (void)self;
    /* No page: the session was opened ahead of the first one, and rests. */
    if (!batch)
        return FM_GPU_DRAW_REST;
    if (!page_width || !page_height)
        return 0;
    scaled = batch->viewport_scale != 0;
    built_width = scaled ? batch->viewport_width : page_width;
    built_height = scaled ? batch->viewport_height : page_height;
    /* The provider builds the batch in the pixels of the output it expects
     * (a viewfinder's are not the page's). Stock composes another output
     * than that one: nothing is drawn, the provider follows the change
     * with a new batch; an output that stays is one the page cannot be
     * drawn on. */
    if (frame->width != built_width || frame->height != built_height) {
        ++state->mismatched;
        return ++mismatches > MISMATCH_LIMIT ? -1 : 0;
    }
    mismatches = 0;
    if (bind_due) {
        if (objects_bind())
            return -1;
        bind_due = 0;
    }
    const unsigned int given = frame_given;
    const int first = given != frame_drawn;
    if (artwork_stale && artwork_upload())
        return -1;
    batch->view_top_first = 0;
    Focal_LayerGLDraw(batch, first ? page.glyphs : 0, page.atlases ? *page.atlases : 0,
                      (int)page_width, (int)page_height, 0, 0);
    frame_drawn = given;
    if (first && Focal_RuntimePictures_times.counter) {
        if (!Focal_RuntimePictures_times.unit_frame)
            Focal_RuntimePictures_times.unit_frame = FM_GpuSession_stats()->frames + 1u;
        ++Focal_RuntimePictures_times.unit_frames;
    }
    if (first && !first_told) {
        /* The first frame of this showing is on the output: the provider
         * may let go of what it kept on the screen until now, in a step
         * of its own (posted to the UI task). */
        first_told = 1;
        FM_FocalHost_schedule();
    }
    ++state->draws;
    state->first_draws += first ? 1u : 0u;
    state->quads = batch->quads;
    state->glyph_bytes += Focal_LayerGLWorkload.glyph_bytes;
    state->glyph_uploads += Focal_LayerGLWorkload.glyph_bytes ? 1u : 0u;
    state->scaled += scaled ? 1u : 0u;
    state->output_width = frame->width;
    state->output_height = frame->height;
    state->draw_calls = Focal_LayerGLWorkload.draw_calls;
    state->filled_pixels = Focal_LayerGLWorkload.filled_pixels;
    state->blended_pixels = Focal_LayerGLWorkload.blended_pixels;
    return 0;
}

static void client_close(void *self, int current)
{
    struct Focal_LayerGL *batch = page.batch;
    unsigned int index;
    (void)self;
    ++Focal_RuntimePicturesGpu_state.closes;
    artwork_forget(current);
    if (objects.where == OBJECTS_KEPT) {
        /* A resting session ends: its objects are in no batch. */
        if (current) {
            gles_delete_textures(1 + X70_GLYPHS_PAGES, objects.textures);
            gles_delete_buffers(2, objects.buffers);
        }
    } else if (objects.where == OBJECTS_BATCH && current) {
        Focal_LayerGL_destroy(batch);
    } else if (objects.where == OBJECTS_BATCH) {
        /* The objects went with the context. */
        for (index = 0; index < 1 + X70_GLYPHS_PAGES; ++index) batch->textures[index] = 0;
        batch->buffers[0] = batch->buffers[1] = 0;
        batch->glyph_allocated = batch->glyph_uploaded = 0;
    }
    objects.where = OBJECTS_NONE;
}

static void lost_pass(void *unused);
static volatile int lost_posted;

/* The session ended by itself, on stock's composing task, and no key may
 * follow: the UI task is told, so that the provider's next step gives the
 * page to the strips. Not at a power off: nothing of ours runs then. */
static void client_ended(void *self)
{
    (void)self;
    /* A session that ended at rest has no page to give to the strips. */
    if (!page.batch || FM_GpuSession_stats()->failed_step == FM_GPU_STEP_STOCK_OFF || lost_posted)
        return;
    if (FM_Tasks_onUi(lost_pass, 0))
        lost_posted = 1;
}

static struct FM_GpuClient client = {
    .open = client_open, .draw = client_draw, .close = client_close, .ended = client_ended,
};

/* ---- UI task ------------------------------------------------------------- */

static void note_session(void)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    const struct FM_GpuSessionStats *stats = FM_GpuSession_stats();
    state->session = (uint32_t)FM_GpuSession_state();
    state->stack_used = FM_GpuSession_stackUsed();
    state->pool_free_shown = stats->memory_open.pool_free;
    state->pool_largest_shown = stats->memory_open.pool_largest;
    state->heap_free_shown = stats->memory_open.heap_free;
    state->pool_free_least = stats->memory_min.pool_free;
    state->pool_largest_least = stats->memory_min.pool_largest;
    state->heap_free_least = stats->memory_min.heap_free;
    state->pool_free_hidden = stats->memory_closed.pool_free;
    state->pool_largest_hidden = stats->memory_closed.pool_largest;
    state->heap_free_hidden = stats->memory_closed.heap_free;
    state->memory_refused = stats->memory_refused;
    if (state->session == FM_GPU_SESSION_UNAVAILABLE) {
        state->failed_step = stats->failed_step;
        state->failed_egl = stats->failed_egl;
        state->failed_gl = stats->failed_gl;
        state->last_step = stats->failed_step;
    }
}

static void client_fill(void)
{
    client.stack = stack;
    client.stack_bytes = STACK_BYTES;
    client.pool_bytes = FOCAL_RUNTIME_PICTURES_GPU_POOL_BYTES;
    client.heap_bytes = FOCAL_RUNTIME_PICTURES_GPU_HEAP_BYTES;
    client.pool_floor = FOCAL_RUNTIME_PICTURES_GPU_POOL_FLOOR;
    client.rest_floor = FOCAL_RUNTIME_PICTURES_GPU_REST_FLOOR;
}

/* The page the session draws from here on, before the session may draw it. */
static void page_set(const struct Focal_RuntimePicturesPage *value)
{
    page = *value;
    page_width = page_height = 0;
    frame_given = frame_drawn = 0;
    first_told = 0;
    mismatches = 0;
    compose_wanted = 0;
    bind_due = 1;
}

static int presenter_show(const struct Focal_RuntimePicturesPage *value)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    if (taken)
        return -1;
    /* A session that ended while it rested (the driver's memory, stock's
     * display): acknowledged here, and a new one is asked for. */
    if (FM_GpuSession_state() == FM_GPU_SESSION_UNAVAILABLE)
        FM_GpuSession_close();
    if (FM_GpuSession_state() == FM_GPU_SESSION_RESTING ||
        FM_GpuSession_state() == FM_GPU_SESSION_WAITING) {
        /* A session is there, resting or opened ahead and not yet at its
         * first composition: the page is its page from here. Neither draws
         * while the lock is held, and a resting one not before it resumes. */
        FM_GpuSession_lock();
        page_set(value);
        FM_GpuSession_unlock();
        if (FM_GpuSession_state() == FM_GPU_SESSION_WAITING || !FM_GpuSession_resume()) {
            taken = 1;
            ++state->shows;
            ++state->resumes;
            note_session();
            return 0;
        }
        /* It ended between the two: a new one. */
        FM_GpuSession_close();
    }
    page_set(value);
    client_fill();
    if (FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &client, 0)) {
        page.batch = 0;
        ++state->refused;
        note_session();
        /* The step an open was refused at (the camera switching off, the
         * driver's memory); an open refused before any step names none. */
        if (FM_GpuSession_stats()->failed_step)
            state->last_step = FM_GpuSession_stats()->failed_step;
        return -1;
    }
    taken = 1;
    ++state->shows;
    note_session();
    return 0;
}

static void presenter_hide(void)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    if (!taken)
        return;
    note_session();
    taken = 0;
    compose_wanted = 0;
    if (keep && !FM_GpuSession_stockOff() && !FM_GpuSession_rest()) {
        /* The session rests: the batch goes with the page's storage, and
         * the GL objects it names stay here for the next page's batch.
         * Should the session end in between, its close has taken them. */
        FM_GpuSession_lock();
        if (objects.where == OBJECTS_BATCH) {
            const struct Focal_LayerGL *batch = page.batch;
            unsigned int index;
            for (index = 0; index < 1 + X70_GLYPHS_PAGES; ++index) objects.textures[index] = batch->textures[index];
            objects.buffers[0] = batch->buffers[0];
            objects.buffers[1] = batch->buffers[1];
            objects.glyph_allocated = batch->glyph_allocated;
            objects.glyph_uploaded = batch->glyph_uploaded;
            objects.glyph_epoch = page.glyph_epoch;
            objects.where = OBJECTS_KEPT;
        }
        page.batch = 0;
        FM_GpuSession_unlock();
        ++state->rests;
    } else {
        /* Under stock's display lock, with no composition running: nothing
         * of the session is left when this returns. */
        FM_GpuSession_close();
        page.batch = 0;
    }
    note_session();
    ++state->hides;
}

static void presenter_lock(void) { FM_GpuSession_lock(); }
static void presenter_unlock(void) { FM_GpuSession_unlock(); }

static int presenter_failed(void)
{
    return taken && FM_GpuSession_state() == FM_GPU_SESSION_UNAVAILABLE;
}

static void lost_pass(void *unused)
{
    (void)unused;
    lost_posted = 0;
    if (presenter_failed())
        FM_FocalHost_schedule();
}

/* One composition for the frame given, asked only when stock is free
 * (FM_StockDisplay_imagesComposeIfFree: never while a composition is under
 * way or a task of stock's waits for one). When stock is not free, a pass
 * on the UI task parks for a tick, so that the task takes its messages, and
 * asks again; it gives up after COMPOSE_PASSES (the next frame asks anew).
 * A composition of stock's own that drew the frame meanwhile ends the
 * asking. */
enum { COMPOSE_PASSES = 200 };

static void compose_pass(void *unused);

static void compose_ask(void)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    if (!taken || !compose_wanted)
        return;
    if (frame_drawn == frame_given) {
        compose_wanted = 0;
        ++state->composes_spared;
        return;
    }
    if (FM_StockDisplay_imagesComposeIfFree()) {
        compose_wanted = 0;
        ++state->composes;
        return;
    }
    ++state->compose_waits;
    if (compose_posted || compose_passes >= COMPOSE_PASSES)
        return;
    if (FM_Tasks_onUi(compose_pass, 0))
        compose_posted = 1;
    else
        ++state->compose_lost;
}

static void compose_pass(void *unused)
{
    (void)unused;
    compose_posted = 0;
    if (!taken || !compose_wanted)
        return;
    ++compose_passes;
    FM_FocalHost_wait(1);
    compose_ask();
}

static int presenter_drawn(void)
{
    /* Stock's own compositions draw the frame too: the asking may end. */
    return !taken || frame_drawn == frame_given;
}

static int presenter_frame(unsigned int width, unsigned int height)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    note_session();
    if (!taken || presenter_failed())
        return -1;
    FM_GpuSession_lock();
    page_width = width;
    page_height = height;
    artwork_stale = 1;
    ++frame_given;
    FM_GpuSession_unlock();
    state->width = width;
    state->height = height;
    ++state->frames;
    /* The page is drawn in stock's compositions: one for this frame. */
    compose_wanted = 1;
    compose_passes = 0;
    compose_ask();
    return 0;
}

void Focal_RuntimePicturesGpu_keep(int on)
{
    keep = on != 0;
    if (!keep)
        Focal_RuntimePicturesGpu_drop();
}

int Focal_RuntimePicturesGpu_warm(void)
{
    struct Focal_RuntimePicturesGpuState *state = &Focal_RuntimePicturesGpu_state;
    if (!keep || taken)
        return -1;
    if (FM_GpuSession_state() == FM_GPU_SESSION_RESTING)
        return 1;
    if (FM_GpuSession_state() != FM_GPU_SESSION_CLOSED)
        return -1;
    page.batch = 0;
    client_fill();
    if (FM_GpuSession_open(FM_GPU_ROUTE_OUTPUT, &client, 0)) {
        ++state->warm_refused;
        note_session();
        return -1;
    }
    /* The context is made in a composition of stock's: one is asked for
     * now, while the caller found stock idle. Stock not free for it: the
     * session goes again with nothing made, and the caller comes back. */
    if (!FM_StockDisplay_imagesComposeIfFree()) {
        FM_GpuSession_close();
        ++state->warm_busy;
        note_session();
        return 0;
    }
    ++state->warms;
    note_session();
    return 1;
}

void Focal_RuntimePicturesGpu_drop(void)
{
    if (taken || FM_GpuSession_state() == FM_GPU_SESSION_CLOSED)
        return;
    FM_GpuSession_close();
    ++Focal_RuntimePicturesGpu_state.drops;
    note_session();
}

int Focal_RuntimePicturesGpu_kept(void)
{
    return !taken && (FM_GpuSession_state() == FM_GPU_SESSION_RESTING ||
                      FM_GpuSession_state() == FM_GPU_SESSION_WAITING);
}

const struct Focal_RuntimePicturesPresenter Focal_RuntimePicturesGpu_presenter = {
    .show = presenter_show, .hide = presenter_hide, .lock = presenter_lock,
    .unlock = presenter_unlock, .frame = presenter_frame, .failed = presenter_failed,
    .drawn = presenter_drawn,
};
