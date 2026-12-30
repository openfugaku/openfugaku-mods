/* The runtime's renderer: the layer tree drawn with layer-gl, and the
 * assets layout measures.
 *
 * VGLIB claims the tree only to build a batch; submission, GL and export run
 * after release. No task waits for a preempted claim holder. A glyph missing
 * from the atlas lays out with an estimate. A job on UILIB rasterizes the
 * wanted glyphs without touching the tree. Incomplete batches keep the
 * current scanout while the requested glyphs are prepared. */
#include "target/fm_focal_host_compile.h"
#include "../../include/target/fm_focal_host_provider.h"
#include "../../include/fm_focal_host_limits.h"
#include "../../include/fm_focal_host_renderer.h"
#include "../../include/fm_focal_host_touch.h"

/* Every body's compiler has the __sync builtins (the X70's GCC 4.6 has no
 * __atomic); these give the acquire/release orders the shared state needs. */
#define FOCAL_LOAD_ACQUIRE(p) __extension__ ({ \
    __typeof__(*(p)) loaded_ = *(volatile __typeof__(*(p)) *)(p); \
    __sync_synchronize(); loaded_; })
#define FOCAL_STORE_RELEASE(p, v) do { \
    __sync_synchronize(); *(volatile __typeof__(*(p)) *)(p) = (v); } while (0)
#define FOCAL_EXCHANGE(p, v) __extension__ ({ \
    __sync_synchronize(); __sync_lock_test_and_set((p), (v)); })
#include "glyph_refusals.h"
#include "glyph_wait.h"
#include "image_progress.h"
#include "fm_post_deadline.h"
#include "api.h"
#include "focal_asset_work.h"
#include "focal_assets.h"
#include "focal_layout_text.h"
#include "focal_page_vectors.h"
#include "x70_gles.h"
#include "focal_layer_gl.h"
#include "focal_layer_gl_occlusion.h"
#include "focal_ui.h"
#include <string.h>

static FM_FOCAL_SHARED volatile unsigned int invalidate_backing;

void FM_FocalFrames_invalidate(void)
{
    __sync_lock_test_and_set(&invalidate_backing, 1);
}

/* Wanted glyphs the job rasterizes per stock font call, and per pass. */
#define GLYPH_JOB_BATCH 8u
#define GLYPH_JOB_PASS 32u
/* A body's limit for one run of the glyph job (target fact); 0: a run ends when the wanted glyphs are
 * there. The X-S10's UI task and its shooting task (reccont) share a core at one priority, and the menu
 * warm-up's glyphs kept that core for 830 ms after a start: both tasks' 48-block mailboxes filled and
 * stock lost a request it never repeats (camera, 2026-12-26). With a limit the job stops at the next
 * batch, sleeps one tick for the other tasks and goes to the end of the UI queue. */
#ifndef FM_FOCAL_GLYPH_JOB_SLICE_MS
#define FM_FOCAL_GLYPH_JOB_SLICE_MS 0u
#endif
#define GLYPH_JOB_WANTED (FM_FOCAL_GLYPH_JOB_SLICE_MS ? GLYPH_JOB_BATCH : GLYPH_JOB_PASS)
/* With a limit a pass also ends at a glyph the app paints from artwork (x70_glyphs_artwork, private
 * code points): one of those can take as long as many letters. */
#define GLYPH_JOB_ENDS_PASS(code) (FM_FOCAL_GLYPH_JOB_SLICE_MS && (code) >= 0xf0000u)
/* Texts components expect to show soon (Focal_prefetchText), queued. */
#ifdef XP4_TARGET
#define PREFETCH_TEXTS 192u /* an X-T4 shooting page holds some 60 rows, each with up to three texts */
#else
#define PREFETCH_TEXTS 64u
#endif
#define PREFETCH_TEXT_BYTES 96u

struct prefetch_text {
    char text[PREFETCH_TEXT_BYTES];
    unsigned int length, size;
};
/* Preparation attempts a frame can wait for its glyphs and images. */
#define PRESENTATION_ASSET_WAITS 2u
/* Missing icons one frame prepares; the rest draw nothing until later
 * frames prepare them. */
#define ICON_FRAME_BUDGET 8u

/* The XPP display driver selects the band count for its scratch backing. */
#ifndef XPP_GL_EVF_DOUBLE_BUFFER
#define XPP_GL_EVF_DOUBLE_BUFFER 0
#endif
#define RENDER_BANDS (XPP_GL_EVF_DOUBLE_BUFFER ? 3u : 2u)

struct band_damage {
    unsigned short top, bottom;
};

struct FM_FocalRenderStorage {
    struct Focal_LayerGL gl;
    struct x70_glyphs *glyphs;
    void *storage_heap, *glyphs_heap;
    struct x70_vectors vectors;
    /* Glyphs layout (UI task) and drawing (VGLIB) found missing, for the
     * glyph job on UILIB. */
    struct x70_glyph_wants layout_wants, draw_wants;
    /* Texts layout (UI task) expects to show soon. The job takes one pass
     * of them per run once nothing is wanted, and stops at a full atlas. */
    struct prefetch_text prefetch[PREFETCH_TEXTS];
    volatile unsigned int prefetch_head; /* written by layout */
    volatile unsigned int prefetch_tail; /* written by the job */
    unsigned int prefetch_at; /* the job's place in the oldest text */
    /* The job's entries left over when the atlas was busy, retried first. */
    struct x70_glyph_want glyph_retry[GLYPH_JOB_PASS];
    unsigned int glyph_retry_count;
    struct FM_FocalGlyphRefusals glyph_refusals;
    volatile unsigned int glyph_job_posted, glyph_job_busy;
    volatile unsigned int release_requested;
    /* Bumped by the job after inserting glyphs. Layout and drawing compare
     * it with the count they last acted on. */
    volatile unsigned int glyph_arrivals;
    unsigned int layout_arrivals, blank_arrivals;
    unsigned int layout_glyph_count, layout_glyph_evictions;
    int glyphs_pending, glyph_frame_open;
    /* Consecutive refreshes held for an opening presentation's assets. */
    unsigned int presentation_waits;
    struct FM_FocalGlyphWait glyph_wait;
    /* The posted glyph job's wait to start; clear once it starts. */
    struct FM_PostDeadline glyph_post;
    unsigned int held_glyph_arrivals, glyph_hold_waiting;
    /* repack_atlas: the atlas's evictions when a frame last drew every glyph,
     * whether a wanted glyph found no room since, whether it emptied the atlas
     * since a whole frame of a finished layout, and whether the frames after
     * that hold until one is whole. */
    unsigned int whole_evictions;
    volatile unsigned int wanted_full, atlas_repacked, repack_hold;
    unsigned int visible_glyph_pages;
    unsigned int frame_opening, drawn_opening;
    int has_drawn_opening, opening_frame;
    volatile unsigned int refresh_opening_metrics;
    /* The last frame drew images missing from the atlases. */
    int drew_blank_images;
    struct Focal_ImageProgress image_progress;
    /* The layers the last drawn frame drew blank glyphs or images in. */
    uint16_t blank_layers[FOCAL_LAYER_GL_BLANK_LAYERS];
    unsigned int blank_layer_count;
    int blank_layer_overflow;
    /* The damage of frames built but held for their icons, not drawn: the
     * backing still shows what preceded them. */
    int16_t held_damage[FM_GL_DAMAGE_RECTS][4];
    unsigned int held_damage_count;
    /* EVF color is retained by scanout, not by the shared scratch texture.
     * These ranges cover the rows each slice still owes to scanout. */
    struct band_damage pending_bands[RENDER_BANDS];
    unsigned int band_count, band_rows, band_alignment;
    int band_opaque;
    /* The batch's translucent pixels over the whole frame (frame
     * coordinates), and one band's share of them in output pixels. */
    unsigned int band_resolve_known;
    struct FM_GLDamage band_frame;
    struct FM_Rect band_resolve[FM_GL_RESOLVE_RECTS];
    struct x70_vector_atlases band_atlases;
    unsigned int glyph_full_count;
    /* The job emptied a full atlas since the last frame drawn whole. */
    unsigned int glyph_atlas_cleared;
    /* Vectors to prepare before they are first drawn: views'
     * (FM_FocalRenderer_planVector). They are prepared on the VGLIB
     * task, which has GL: when GL is created, or on a frame that shows
     * nothing new. While a plan waits, the renderer counts as animating, so
     * the output boundary after a frame on screen brings a quiet one. */
    struct Focal_LayoutAssets planned;
    volatile unsigned int plan_pending;
    /* Layout's text measurement and display-list collection. */
    struct Focal_Collector collector;
    unsigned int width, height;
    /* The layout task publishes its size with the tree. VGLIB keeps that
     * size through submission and every band of the same frame. */
    unsigned int layout_width, layout_height, frame_width, frame_height;
    /* The output's own pixels: width and height are its laid out size. */
    unsigned int output_width, output_height;
    int error;
    unsigned char glyph_stack[FM_FOCAL_RENDER_STACK_BYTES] __attribute__((aligned(8)));
    unsigned char vector_stack[FM_FOCAL_RENDER_STACK_BYTES] __attribute__((aligned(8)));
    struct Focal_VectorDescriptors frame_vectors;
    /* Whether this frame's visible images differ from the last frame's. */
    int frame_vectors_changed;
    /* The lists and atlases as the last preparation left them with nothing
     * pending: while they are unchanged, a frame prepares nothing. */
    struct {
        unsigned int retained, icons, page, artwork;
        int keep, valid;
    } prepared;
    struct Focal_LayoutAssets frame_planned;
    unsigned int frame_revision, frame_plan_pending;
    int frame_has_damage, frame_active;
    /* The batch in `gl` was built from the tree as the backing last drew it:
     * a frame that changes nothing on screen draws from it without a build. */
    int batch_current;
    struct FM_GLDamage damage, *frame_damage;
    /* Whether incremental damage is valid. On retained targets, the backing
     * holds the last draw. On banded targets, pending rows bridge the tree's
     * latest damage snapshot and the rows already in scanout. */
    int backing_valid;
    struct Focal_PageVectors page_artwork;
    volatile unsigned int release_page_artwork;
    /* The panel moved: the switch's graphics pool reset may have taken the
     * artwork atlases, so the next frame rebuilds them before drawing. */
    volatile unsigned int panel_artwork_dirty;
    /* The display was released to close the app: draw nothing more of it. */
    volatile unsigned int app_closing;
    /* The toolkit retains the claimed pass until scanout; no sequence is
     * copied into renderer storage. */
    const struct Focal_FramePass *pass;
};

static FM_FOCAL_SHARED struct FM_FocalRenderStorage *session_render_storage;
/* The display moved to another panel: repaint the whole page once. */
static volatile unsigned int panel_repaint;

static void panel_changed(void *context)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    (void)context;
    FOCAL_STORE_RELEASE(&panel_repaint, 1u);
    if (s) {
        s->panel_artwork_dirty = 1;
        /* The display releases the old panel's scanout lease before it takes
         * the new one. Return artwork, icon and glyph GL textures to the
         * graphics pool now, while the new lease can still fit, instead of
         * waiting for the first draw on the new panel (which needs that lease
         * first). CPU glyph pages stay warm and re-upload on the next draw. */
        Focal_PageVectors_close(&s->page_artwork);
        if (s->vectors.page_size) {
            x70_vectors_destroy(&s->vectors);
            s->vectors.page_size = 0;
        }
        Focal_LayerGL_releaseGlyphs(&s->gl);
    }
    FM_FocalHost_schedule();
}
static FM_FOCAL_SHARED unsigned int drawn_revision;
/* Labels drawn past their clip though fully condensed (X70_FONT_FIT);
 * walkthroughs require none. */
FM_FOCAL_SHARED unsigned int FM_FocalRenderer_unfitLabels;
/* The same count for the latest layout alone: what is on screen now. */
FM_FOCAL_SHARED unsigned int Focal_unfitLabelsLastBuild;
FM_FOCAL_SHARED volatile unsigned int FM_FocalRenderer_glyphFrameProbe[8];
/* The last late glyph wait: FM_FOCAL_ERROR_GLYPH_LATE, its time and how
 * many waits ran late. USB-readable; the runtime does not fail for them. */
FM_FOCAL_SHARED volatile int FM_FocalRenderer_glyphLate[3];
/* Glyphs the font refused since the camera started, each drawn as an empty
 * cell: a fault, logged for the bug report. Walkthroughs require none. */
FM_FOCAL_SHARED volatile unsigned int FM_FocalRenderer_glyphsRefused;
/* Frames that drew more blank layers than the list holds and so repainted
 * the whole screen when their assets arrived; walkthroughs require none. */
FM_FOCAL_SHARED unsigned int FM_FocalRenderer_blankLayerOverflows;
/* The assets in the frame actually published to the display. */
FM_FOCAL_SHARED volatile unsigned int FM_FocalRenderer_presentedAssetsPending = 1;
static unsigned int submitted_assets_pending = 1;

static void glyph_job(void);

static int storage_release_requested(struct FM_FocalRenderStorage *s)
{
    return __sync_val_compare_and_swap(&s->release_requested, 0, 0) != 0;
}

/* glyph_job_posted: idle, posted, or posted with wants queued after the
 * running job may have taken its last look at them. */
enum { GLYPH_JOB_IDLE, GLYPH_JOB_POSTED, GLYPH_JOB_AGAIN };

/* Posts the glyph job: nonzero when UILIB's queue refused it. Its deadline
 * is armed before the post (UILIB can start the job at once) and runs from a
 * clock read after it, so a poster preempted between the two never starts
 * it early (tests/interleave/glyph_wait_interleave_check.c). */
static int post_glyph_job(struct FM_FocalRenderStorage *s)
{
    const unsigned int ticket = FM_PostDeadline_arm(&s->glyph_post);
    if (FM_FocalHostProvider_postGlyphJob(glyph_job)) {
        FM_PostDeadline_clear(&s->glyph_post);
        return 1;
    }
    FM_PostDeadline_stamp(&s->glyph_post, ticket, FM_FocalHost_timestampMs());
    return 0;
}

/* UI task or VGLIB: start the glyph job unless it is already queued. A
 * queued or running job is asked to run again, so a want added after its
 * last look is not left waiting for a job that already finished. */
static void queue_glyph_job(struct FM_FocalRenderStorage *s)
{
    /* Claim the posted state before looking at the release flag. release_storage
     * sets that flag first and frees only when nothing is posted, so a claim
     * that lands first keeps the storage alive through the post, and a release
     * that lands first is seen here. */
    while (!__sync_bool_compare_and_swap(&s->glyph_job_posted, GLYPH_JOB_IDLE, GLYPH_JOB_POSTED))
        if (__sync_bool_compare_and_swap(&s->glyph_job_posted, GLYPH_JOB_POSTED, GLYPH_JOB_AGAIN) ||
            s->glyph_job_posted == GLYPH_JOB_AGAIN) return;
    if (storage_release_requested(s)) {
        __sync_lock_release(&s->glyph_job_posted);
        return;
    }
    if (post_glyph_job(s)) {
        s->error = FM_FOCAL_ERROR_ASSET_POST;
        FM_FocalHost_schedule();
        __sync_lock_release(&s->glyph_job_posted);
    }
}

static int stack_guard_intact(const unsigned char *stack)
{
    for (unsigned int i = 0; i < 32; ++i)
        if (stack[i] != 0xa5) return 0;
    return 1;
}

struct vector_call {
    struct FM_FocalRenderStorage *storage;
    const struct Focal_LayoutAssets *assets;
    int result;
    unsigned int missing; /* icons left for later frames */
    unsigned int icon_budget;
    int keep; /* keep page artwork no frame shows */
};

static void prepare_vectors_on_stack(void *opaque)
{
    struct vector_call *call = opaque;
    struct Focal_LayoutAssets icons = {0};
    unsigned int i;
    int page_warmed = 0;
    for (i = 0; i < call->assets->vector_count; ++i) {
        const struct Focal_VectorAsset *asset = &call->assets->vectors[i];
        unsigned int page = Focal_vectorPageSize(FM_FocalHost__scene.artwork, asset);
        if (!page) continue;
        if (page == X70_VECTORS_NATIVE_PAGE) {
            icons.vectors[icons.vector_count++] = *asset;
        } else if (!page_warmed && !call->storage->page_artwork.cache.count &&
                   !x70_vectors_find_painted(&call->storage->page_artwork.cache,
                                             asset->id, asset->size, asset->width,
                                             asset->paint_set)) {
            /* Pre-warm one large page diagram (e.g. FUNCTION SETTING's body
             * art) on a quiet frame while no page artwork is resident yet. */
            struct x70_vectors *cache = &call->storage->page_artwork.cache;
            if (!Focal_PageVectors_configure(&call->storage->page_artwork,
                                             FM_FocalHost__scene.artwork, page) &&
                cache->page_size == page) {
                x70_vectors_frame(cache);
                (void)FM_FocalHost__scene.artwork->ensure(cache, asset, 1, asset->size);
            }
            page_warmed = 1;
        }
    }
    call->result = Focal_prepareLayoutVectors(&icons, &call->storage->vectors, FM_FocalHost__scene.artwork, 0, 0);
}

static void prepare_page_vectors_on_stack(void *opaque)
{
    struct vector_call *call = opaque;
    int missing = Focal_screenVectorsPrepare(&call->storage->vectors, FM_FocalHost__scene.artwork,
                                               &call->storage->frame_vectors, call->icon_budget);
    call->result = missing < 0 ? -1 : 0;
    call->missing = missing > 0 ? (unsigned int)missing : 0;
    if (!call->result) call->result = Focal_PageVectors_prepare(&call->storage->page_artwork, FM_FocalHost__scene.artwork,
                                              &call->storage->frame_vectors, &call->storage->vectors,
                                              call->keep);
}

/* VGLIB uses its own stack after releasing the tree claim. */
static int prepare_vectors(struct FM_FocalRenderStorage *s,
                           const struct Focal_LayoutAssets *assets)
{
    struct vector_call call = {s, assets, FM_FOCAL_ERROR_VECTOR_PREPARE, 0, 0};
    FM_FocalHostProvider_runOnStack(s->vector_stack + sizeof s->vector_stack,
                            prepare_vectors_on_stack, &call);
    if (!stack_guard_intact(s->vector_stack)) return FM_FOCAL_ERROR_STACK_GUARD;
    return call.result ? FM_FOCAL_ERROR_VECTOR_PREPARE : 0;
}

/* Up to one pass of wanted glyphs, left-over entries first, without the
 * ones the atlas already has. A wanted glyph a prefetch inserted since it
 * was wanted counts as arrived. Only the job writes the atlas, so it reads
 * the atlas without the lock. */
static unsigned int take_wanted(struct FM_FocalRenderStorage *s,
                                struct x70_glyph_want *pass, int *arrived)
{
    unsigned int count = 0, i;
    struct x70_glyph_want want;
    for (i = 0; i < s->glyph_retry_count; ++i) pass[count++] = s->glyph_retry[i];
    s->glyph_retry_count = 0;
    while (count < GLYPH_JOB_WANTED &&
            (x70_glyph_wants_take(&s->draw_wants, &want) ||
             x70_glyph_wants_take(&s->layout_wants, &want))) {
        if (x70_glyphs_find(s->glyphs, want.code, want.size)) {
            *arrived = 1;
            continue;
        }
        for (i = 0; i < count; ++i)
            if (pass[i].code == want.code && pass[i].size == want.size) break;
        if (i == count) pass[count++] = want;
        if (GLYPH_JOB_ENDS_PASS(want.code)) break;
    }
    return count;
}

static int prefetch_pending(const struct FM_FocalRenderStorage *s)
{
    return s->prefetch_tail != s->prefetch_head;
}

/* Up to one batch of the queued texts' glyphs the atlas lacks, oldest text
 * first. */
static unsigned int take_prefetch(struct FM_FocalRenderStorage *s,
                                  struct x70_glyph_want *pass)
{
    unsigned int count = 0, i;
    while (count < GLYPH_JOB_BATCH && prefetch_pending(s)) {
        __sync_synchronize();
        const struct prefetch_text *text = &s->prefetch[s->prefetch_tail % PREFETCH_TEXTS];
        const char *cursor = text->text + s->prefetch_at, *end = text->text + text->length;
        if (cursor >= end) {
            s->prefetch_at = 0;
            __sync_synchronize();
            ++s->prefetch_tail;
            continue;
        }
        unsigned int code = x70_utf8_next(&cursor, end);
        s->prefetch_at = (unsigned int)(cursor - text->text);
        if (x70_glyphs_find(s->glyphs, code, text->size)) continue;
        for (i = 0; i < count; ++i)
            if (pass[i].code == code && pass[i].size == text->size) break;
        if (i == count) pass[count++] = (struct x70_glyph_want){code, text->size};
        if (GLYPH_JOB_ENDS_PASS(code)) break;
    }
    return count;
}

/* Glyphs still missing while pages go round, or with no page to take: those
 * of this screen lie scattered over most pages, which keeps the pages, and
 * the one or two left never hold the rest at once. Each batch then evicts the
 * one before it, for ever. Emptied, the atlas packs the screen together; once
 * until a frame draws whole and layout misses nothing, so a screen that can't
 * fit doesn't flicker. A screen that fits evicts a page or two on its way. */
static void repack_atlas(struct FM_FocalRenderStorage *s)
{
    enum { ROUND = 3 };
    if (s->glyph_atlas_cleared || s->atlas_repacked ||
        (!s->wanted_full && s->glyphs->evictions - s->whole_evictions < ROUND) ||
        !(x70_glyph_wants_pending(&s->draw_wants) || x70_glyph_wants_pending(&s->layout_wants))) return;
    if (!x70_glyphs_clear_idle(s->glyphs)) return;
    s->atlas_repacked = 1;
    s->wanted_full = 0;
    FOCAL_STORE_RELEASE(&s->repack_hold, 2u);
}

/* Rasterize one pass, a stock font call per size and batch. Returns 1 when
 * the atlas changed or 0 when unchanged. A busy atlas keeps
 * the remaining wanted entries for the next run. Prefetched text (`wanted` 0)
 * never empties the atlas and is dropped when the atlas is busy: the one
 * clear and the retries belong to the frame that waits. */
static int rasterize_pass(struct FM_FocalRenderStorage *s,
                          struct x70_glyph_want *pass, unsigned int count, int wanted)
{
    int changed = 0;
    for (unsigned int i = 0; i < count; ++i) {
        char utf8[GLYPH_JOB_BATCH * 4u + 1u];
        unsigned int size = pass[i].size, length = 0, batched = 0, j;
        if (!size) continue;
        for (j = i; j < count && batched < GLYPH_JOB_BATCH; ++j) {
            if (pass[j].size != size) continue;
            unsigned int encoded = x70_utf8_encode(utf8 + length, pass[j].code);
            if (encoded) length += encoded, ++batched;
            pass[j].size = 0; /* taken */
        }
        if (!length) continue;
        unsigned int glyphs = s->glyphs->count, evictions = s->glyphs->evictions;
        /* A refused glyph is an empty cell, so no frame waits for it.
         * Nothing a held frame waits for frees a page of a full atlas. */
        unsigned int refused = 0, refused_code = 0;
        int result = x70_glyphs_ensure_or_empty(s->glyphs, utf8, length, size,
                                                &refused, &refused_code,
                                                wanted && FOCAL_LOAD_ACQUIRE(&s->glyph_hold_waiting)
                                                    ? &s->glyph_atlas_cleared : 0);
        if (refused) {
            const unsigned int before = FM_FocalRenderer_glyphsRefused, total = before + refused;
            FM_FocalRenderer_glyphsRefused = total;
            FM_FocalGlyphRefusals_add(&s->glyph_refusals, refused);
            /* The log keeps the newest events: write a line each time the
             * total passes a power of two, not one per glyph. */
            if ((before ^ total) > before)
                FM_FocalHostProvider_text("FocalUI glyph refused",
                                           refused_code | X70_GLYPH_HEIGHT(size) << 24);
        }
        if (!result || glyphs != s->glyphs->count || evictions != s->glyphs->evictions)
            changed = 1;
        if (result == X70_GLYPHS_BUSY) {
            /* Keep this batch and everything after it. */
            const char *cursor = utf8, *end = utf8 + length;
            while (wanted && cursor < end && s->glyph_retry_count < GLYPH_JOB_PASS) {
                s->glyph_retry[s->glyph_retry_count++] =
                    (struct x70_glyph_want){x70_utf8_next(&cursor, end), size};
            }
            for (j = i + 1; wanted && j < count && s->glyph_retry_count < GLYPH_JOB_PASS; ++j)
                if (pass[j].size) s->glyph_retry[s->glyph_retry_count++] = pass[j];
            s->glyph_job_busy = 1;
            return changed;
        }
        if (result == X70_GLYPHS_FULL) {
            ++s->glyph_full_count;
            if (wanted) s->wanted_full = 1;
        }
    }
    return changed;
}

static unsigned int glyph_slice_start_ms;
/* Glyphs a finished slice brought that no frame has been told of yet. */
static unsigned char glyph_slice_arrived;

static int glyph_slice_over(void)
{
    return FM_FOCAL_GLYPH_JOB_SLICE_MS &&
        FM_Elapsed_waited(FM_FocalHost_timestampMs(), glyph_slice_start_ms, FM_FOCAL_GLYPH_JOB_SLICE_MS);
}

/* The page's between_work, on the UI task. */
static void between_work(void)
{
    const struct FM_FocalPage *page = FM_FocalHost__scene.page;
    if (page && page->between_work) page->between_work();
}

static void glyph_job_on_stack(void *context)
{
    struct FM_FocalRenderStorage *s = context;
    struct x70_glyph_want pass[GLYPH_JOB_PASS];
    unsigned int count;
    int changed = 0, wanted = 0;
    if (!storage_release_requested(s) && !s->error) repack_atlas(s);
    while (!storage_release_requested(s) && !s->error && !s->glyph_job_busy &&
           (count = take_wanted(s, pass, &changed))) {
        wanted = 1;
        changed |= rasterize_pass(s, pass, count, 1);
        if (glyph_slice_over()) break;
    }
    /* A run of their own: the frame that waits for the wanted glyphs goes first. */
    if (!wanted && !storage_release_requested(s) && !s->error && !s->glyph_job_busy)
        changed |= FM_FocalGlyphRefusals_ask(&s->glyph_refusals, s->glyphs, FM_FocalHost_timestampMs(),
                                           &s->glyph_job_busy);
    /* A held frame needs the job to return before it can use its glyphs.
     * Leave speculative text queued for the follow-up job. It takes the pages
     * unused the longest, never one the latest frame drew from: a warm atlas
     * has no free page. With none to take, the rest of the queue is dropped. */
    const unsigned int full = s->glyph_full_count;
    for (unsigned int batches = 0; batches < GLYPH_JOB_PASS / GLYPH_JOB_BATCH &&
         !storage_release_requested(s) && !s->error && !s->glyph_job_busy &&
         !FOCAL_LOAD_ACQUIRE(&s->glyph_hold_waiting) && prefetch_pending(s) && !glyph_slice_over(); ++batches) {
        if (!(count = take_prefetch(s, pass))) continue;
        changed |= rasterize_pass(s, pass, count, 0);
        if (s->glyph_full_count != full) {
            s->prefetch_at = 0;
            s->prefetch_tail = s->prefetch_head;
        }
    }
    if (changed) __sync_fetch_and_add(&s->glyph_arrivals, 1);
}

/* UILIB, where stock's font engine runs. Never touches the tree: layout
 * and drawing notice the arrival when the session next steps. */
static void glyph_job(void)
{
    /* The storage may be gone before a queued delivery runs. release_storage
     * clears the session pointer before it frees, and frees only between
     * jobs, so both reads gate every access below. */
    struct FM_FocalRenderStorage *s = FOCAL_LOAD_ACQUIRE(&session_render_storage);
    unsigned int arrivals;
    int keep_posted = 0;
    if (!s || !FOCAL_LOAD_ACQUIRE(&s->glyph_job_posted)) return;
    arrivals = s->glyph_arrivals;
    const unsigned int started = FM_FocalHost_timestampMs();
    FM_PostDeadline_clear(&s->glyph_post);
    if (FM_FOCAL_GLYPH_JOB_SLICE_MS) glyph_slice_start_ms = started;
    if (!storage_release_requested(s)) {
        FM_FocalHostProvider_runOnStack(s->glyph_stack + sizeof s->glyph_stack,
                                glyph_job_on_stack, s);
        if (!storage_release_requested(s) && !stack_guard_intact(s->glyph_stack))
            s->error = FM_FOCAL_ERROR_STACK_GUARD;
    }
    FM_FocalRenderer_glyphFrameProbe[7] = FM_Elapsed_since(FM_FocalHost_timestampMs(), started);
    /* A slice that ended before the wanted glyphs did: the frame that waits for them is told by the last. */
    int sliced = 0;
    if (FM_FOCAL_GLYPH_JOB_SLICE_MS && !storage_release_requested(s) && !s->error && !s->glyph_job_busy) {
        sliced = x70_glyph_wants_pending(&s->layout_wants) || x70_glyph_wants_pending(&s->draw_wants);
        if (sliced || prefetch_pending(s)) FM_FocalHost_wait(1);
    }
    /* Wants added while the job ran; a busy atlas waits for a frame end.
     * After an error the job takes nothing (glyph_job_on_stack), so posting
     * it again would only re-post it and the host step for ever and keep the
     * UI task from reading keys. */
    if (!storage_release_requested(s) && !s->error && !s->glyph_job_busy &&
        (x70_glyph_wants_pending(&s->layout_wants) ||
         x70_glyph_wants_pending(&s->draw_wants) || prefetch_pending(s) ||
         FM_FocalGlyphRefusals_pending(&s->glyph_refusals))) {
        /* What stood in the font's way gets a tick to go. */
        if (FM_FocalGlyphRefusals_pending(&s->glyph_refusals)) FM_FocalHost_wait(1);
        if (!post_glyph_job(s)) keep_posted = 1;
        else if (!storage_release_requested(s)) {
            s->error = FM_FOCAL_ERROR_ASSET_POST;
            FM_FocalHost_schedule();
        }
    }
    /* Read the release flag before the posted state goes back: release_storage
     * frees the storage as soon as it sees no posted job, so nothing below may
     * touch s after the clear. */
    const int released = storage_release_requested(s);
    if (sliced && keep_posted) {
        if (arrivals != s->glyph_arrivals) glyph_slice_arrived = 1;
    } else if (!released) {
        const unsigned int held = FOCAL_EXCHANGE(&s->glyph_hold_waiting, 0u);
        const int told = FM_FOCAL_GLYPH_JOB_SLICE_MS ? glyph_slice_arrived : 0;
        if (FM_FOCAL_GLYPH_JOB_SLICE_MS) glyph_slice_arrived = 0;
        if (arrivals != s->glyph_arrivals || told || s->error)
            FM_FocalHost_schedule();
        /* A held frame is built again even when layout keeps its tree:
         * otherwise its glyph wait outlives it. */
        if (held)
            FM_GLDisplay_requestFrame(FM_FocalRenderer_glDisplay());
    }
    /* Keep the posted bit through the callback's final access to s. Disposal
     * waits on it and must not free storage between this callback and its tail. */
    if (keep_posted) return;
    if (__sync_bool_compare_and_swap(&s->glyph_job_posted, GLYPH_JOB_POSTED, GLYPH_JOB_IDLE)) {
        if (released) FM_FocalHost_schedule();
        return;
    }
    /* Wants were queued while this job ran: run it again. */
    s->glyph_job_posted = GLYPH_JOB_POSTED;
    if (released || s->error) {
        __sync_lock_release(&s->glyph_job_posted);
    } else {
        if (post_glyph_job(s)) {
            s->error = FM_FOCAL_ERROR_ASSET_POST;
            FM_FocalHost_schedule();
            __sync_lock_release(&s->glyph_job_posted);
        }
    }
}

unsigned int FM_FocalFrames_bytes(enum FM_FocalBuffer buffer)
{
    return buffer == FM_FOCAL_BUFFER_RENDER_STORAGE ? sizeof(struct FM_FocalRenderStorage) :
        buffer == FM_FOCAL_BUFFER_GLYPH_CACHE ? sizeof(struct x70_glyphs) : 0u;
}

/* The atlas pixels a build holds apart from the cache state (0 otherwise). */
#ifdef X70_GLYPHS_EXTERNAL_PAGES
#define GLYPH_PAGE_STORAGE_BYTES (X70_GLYPHS_PAGES * X70_GLYPHS_PAGE_BYTES)
#endif

/* An output finer than its layout is drawn through a native viewport of its
 * own pixels, as a body with a fixed render viewport is. */
static int output_scaled(const struct FM_FocalRenderStorage *s)
{
    return s->output_width != s->width;
}

static void set_output(struct FM_FocalRenderStorage *s, unsigned int width, unsigned int height)
{
    s->output_width = width;
    s->output_height = height;
    FM_FocalHost_layoutSize(&width, &height);
    s->width = width;
    s->height = height;
}

/* Text is measured and rasterized at the viewport's pixels. */
static void scale_collector(struct FM_FocalRenderStorage *s)
{
    unsigned short width, height;
    const int scaled = FM_FocalHostProvider_renderViewport(&width, &height);
    if (!s->width || !s->height) return;
    s->collector.scale_x = (float)(scaled ? width : s->output_width) / (float)s->width;
    s->collector.scale_y = (float)(scaled ? height : s->output_height) / (float)s->height;
}

static void set_viewport(struct FM_FocalRenderStorage *s)
{
    s->gl.viewport_scale = 1;
    if (FM_FocalHostProvider_renderViewport(&s->gl.viewport_width, &s->gl.viewport_height)) return;
    s->gl.viewport_scale = (unsigned char)output_scaled(s);
    if (s->gl.viewport_scale) {
        s->gl.viewport_width = (unsigned short)s->output_width;
        s->gl.viewport_height = (unsigned short)s->output_height;
    }
}

/* GL's damage is in the output's pixels. */
static void output_damage(const struct FM_FocalRenderStorage *s, struct FM_GLDamage *out)
{
    if (output_scaled(s))
        Focal_LayerGL_viewportDamage(&s->gl, (int)s->frame_width, (int)s->frame_height,
                                     &s->damage, out);
    else *out = s->damage;
}

static int create_storage(void)
{
    struct FM_FocalRenderStorage *s;
    unsigned int width = 0, height = 0;
    if (!FM_FocalHost_outputSize(&width, &height)) return 1;
    if (FM_FocalHostProvider_prepareStorage(width, height) < 0)
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    s = FM_FocalHost__reserve(FM_FOCAL_BUFFER_RENDER_STORAGE, sizeof *s, 8);
    if (!s) return FM_FOCAL_ERROR_SPARE_MEMORY;
    memset(s, 0, sizeof *s);
    s->glyphs = FM_FocalHost__reserve(FM_FOCAL_BUFFER_GLYPH_CACHE,
                                      sizeof *s->glyphs, 8);
    if (!s->glyphs) {
        FM_FocalHostProvider_release(s);
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    }
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    s->glyphs->pages = FM_FocalHost__reserve(FM_FOCAL_BUFFER_GLYPH_PAGES,
                                             GLYPH_PAGE_STORAGE_BYTES, 64);
    if (!s->glyphs->pages) {
        FM_FocalHostProvider_release(s->glyphs);
        FM_FocalHostProvider_release(s);
        return FM_FOCAL_ERROR_SPARE_MEMORY;
    }
#endif
    memset(s->glyph_stack, 0xa5, 32);
    memset(s->vector_stack, 0xa5, 32);
    Focal_LayerGL_init(&s->gl);
    Focal_LayerGL_setAllocator(&s->gl, FM_FocalHostProvider_allocate, FM_FocalHostProvider_free);
    set_output(s, width, height);
    s->layout_width = s->width;
    s->layout_height = s->height;
    x70_glyphs_init_deferred(s->glyphs, X70_STOCK_FONT_TRACKING);
    Focal_Collector_begin(&s->collector, s->glyphs, 0, &s->layout_wants);
    scale_collector(s);
    session_render_storage = s;
    FM_FocalRenderer_presentedAssetsPending = 1;
    submitted_assets_pending = 1;
    return 0;
}

/* UI task: queue a text to prepare ahead of need; dropped (0) while the
 * queue is full. */
static int prefetch_text(Clay_StringSlice text, const Clay_TextElementConfig *config,
                         void *context)
{
    struct FM_FocalRenderStorage *s = context;
    unsigned int head = s->prefetch_head, length;
    if (!config || text.length <= 0 || storage_release_requested(s) ||
        head - s->prefetch_tail >= PREFETCH_TEXTS)
        return 0;
    struct prefetch_text *entry = &s->prefetch[head % PREFETCH_TEXTS];
    length = (unsigned int)text.length;
    if (length > PREFETCH_TEXT_BYTES) {
        length = PREFETCH_TEXT_BYTES;
        while (length && ((unsigned char)text.chars[length] & 0xc0u) == 0x80u) --length;
    }
    memcpy(entry->text, text.chars, length);
    entry->length = length;
    {
        unsigned int sz = x70_glyphs_font_size(config->fontId, config->fontSize);
        if (s->collector.scale_x > 0.0f && s->collector.scale_y > 0.0f &&
            (s->collector.scale_x != 1.0f || s->collector.scale_y != 1.0f)) {
            int sh = (int)((float)X70_GLYPH_HEIGHT(sz) * s->collector.scale_y + 0.5f);
            int sw = (int)((float)X70_GLYPH_WIDTH(sz) * s->collector.scale_x + 0.5f);
            if (sh < 1) sh = 1;
            if (sh > 99) sh = 99;
            if (sw < 1) sw = 1;
            if (sw > sh) sw = sh;
            sz = X70_GLYPH_SIZE((unsigned int)sh, (unsigned int)sw);
        }
        entry->size = x70_glyphs_atlas_size(sz);
    }
    __sync_synchronize();
    s->prefetch_head = head + 1u;
    return 1;
}

/* The host's toolkit measures and collects through the collector. */
int FM_FocalFrames_storage(unsigned int *width, unsigned int *height,
                           struct Focal_LayerLayoutHooks *hooks)
{
    struct FM_FocalRenderStorage *s;
    int result;
    if (!session_render_storage && (result = create_storage())) return result;
    s = session_render_storage;
    *width = s->output_width;
    *height = s->output_height;
    *hooks = (struct Focal_LayerLayoutHooks){
        .measure = Focal_Collector_measureText, .measure_context = &s->collector,
        .collect = Focal_Collector_item, .collect_context = &s->collector,
        .pass_begin = Focal_layoutPassBegin,
        .prefetch = prefetch_text, .prefetch_context = s,
        .estimated = Focal_Collector_estimated,
        .undimmed_drawers = &Focal_LayerGL_undimmedDrawers};
    return 0;
}

void FM_FocalRenderer_planSizedVector(unsigned int id, unsigned int width, unsigned int height)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    unsigned int i;
    if (!s || !id || !height) return;
    const unsigned int px_h = Focal_DL_imagePixels((float)height, s->collector.scale_y);
    const unsigned int px_w = width ? Focal_DL_imagePixels((float)width, s->collector.scale_x) : 0u;
    if (!px_h || x70_vectors_find_painted(&s->vectors, id, px_h, px_w, 0) ||
        x70_vectors_find_painted(&s->page_artwork.cache, id, px_h, px_w, 0)) return;
    for (i = 0; i < s->planned.vector_count; ++i)
        if (s->planned.vectors[i].id == id && s->planned.vectors[i].size == px_h &&
            s->planned.vectors[i].width == px_w) return;
    if (s->planned.vector_count == X70_VECTORS_MAX) return;
    s->planned.vectors[s->planned.vector_count].id = id;
    s->planned.vectors[s->planned.vector_count].size = px_h;
    s->planned.vectors[s->planned.vector_count].width = (unsigned short)px_w;
    s->planned.vectors[s->planned.vector_count].paint_set = 0;
    ++s->planned.vector_count;
    s->plan_pending = 1;
}

void FM_FocalRenderer_planVector(unsigned int id, unsigned int size)
{
    FM_FocalRenderer_planSizedVector(id, 0u, size);
}

int FM_FocalRenderer_glyphBounds(unsigned int code, unsigned int size,
                                 int *left, unsigned int *width)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    return s && Focal_Collector_glyphBounds(&s->collector, code, size, left, width);
}

/* A new app's tree starts empty: nothing drawn of the old one is valid. */
void FM_FocalFrames_reset(void)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    Focal_Collector_begin(&s->collector, s->glyphs, 0, &s->layout_wants);
    scale_collector(s);
    s->backing_valid = 0;
    s->presentation_waits = 0;
    s->has_drawn_opening = 0;
    s->refresh_opening_metrics = 0;
    s->glyph_wait.active = 0;
    FOCAL_STORE_RELEASE(&s->glyph_hold_waiting, 0u);
    s->app_closing = 0;
}

FM_FOCAL_SHARED struct FM_GLDisplay FM_FocalRenderer_display;

struct FM_GLDisplay *FM_FocalRenderer_glDisplay(void) { return &FM_FocalRenderer_display; }
struct FM_GLDisplay *FM_FocalFrames_glDisplay(void) { return &FM_FocalRenderer_display; }
/* A page draws with this renderer and no other. */
int FM_FocalFrames_admit(const struct FM_FocalPage *page)
{
    return page->frames ? FM_FOCAL_ERROR_INVALID_CONFIG : 0;
}
int FM_FocalFrames_still(void) { return 0; }

/* The camera GL session as the portable frame provider's display. */
enum FM_FocalDisplayState FM_FocalFrames_state(void)
{
    switch (FM_GLDisplay_state(&FM_FocalRenderer_display)) {
    case FM_GL_CLOSED: return FM_FOCAL_DISPLAY_CLOSED;
    case FM_GL_OPENING: return FM_FOCAL_DISPLAY_OPENING;
    case FM_GL_RUNNING: return FM_FOCAL_DISPLAY_RUNNING;
    case FM_GL_CLOSING: return FM_FOCAL_DISPLAY_CLOSING;
    case FM_GL_FAILED: return FM_FOCAL_DISPLAY_FAILED;
    }
    return FM_FOCAL_DISPLAY_FAILED;
}

int FM_FocalFrames_hidden(void)
{
    return FM_GLDisplay_hidden(&FM_FocalRenderer_display);
}

int FM_FocalFrames_released(void)
{
    return FM_GLDisplay_released(&FM_FocalRenderer_display);
}

int FM_FocalFrames_presentationTime(unsigned int periods_ahead, unsigned int *now)
{
    *now = FM_GLDisplay_presentationTime(&FM_FocalRenderer_display, periods_ahead);
    return 1;
}

void FM_FocalFrames_present(void) { FM_GLDisplay_requestFrame(&FM_FocalRenderer_display); }
void FM_FocalFrames_requestFrame(void)
{
    FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
}

static void latch_display_errors(const struct FM_GLStats *stats)
{
    if (stats && stats->error) {
        FM_FocalDisplayStatus.gl_error = stats->gl_error;
        FM_FocalDisplayStatus.egl_error = stats->egl_error;
    }
}

int FM_FocalFrames_error(void)
{
    const struct FM_GLStats *stats = FM_GLDisplay_stats(&FM_FocalRenderer_display);
    latch_display_errors(stats);
    return stats->error;
}

/* Create the renderer and open GL hidden, so the host lays out the warm
 * app's first screen before it is shown. */
static const struct FM_GLView renderer_view;

int FM_FocalFrames_open(void)
{
    int result;
    unsigned int width, height;
    struct FM_GLContextConfig config = {0};
    struct FM_GLDisplayStorage storage = {0};
    /* TEARDOWN closes GL and stops it reopening: nothing new starts. */
    if (FM_FocalHostProvider_stopping()) return FM_FOCAL_ERROR_STOPPING;
    if (FM_GLDisplay_state(&FM_FocalRenderer_display) != FM_GL_CLOSED) return 0;
    /* GL takes its surface's size from the output: open on one it fits. */
    if (!FM_FocalHost_outputSize(&width, &height)) return 1;
    if (!session_render_storage && !FM_FocalHost__onDemand() &&
        (result = create_storage())) return result;
    if (session_render_storage && session_render_storage->error) return session_render_storage->error;
    FM_FocalHostProvider_displayStorage(&config, &storage);
    return FM_GLDisplay_open(&FM_FocalRenderer_display, &renderer_view, &config, &storage, 1);
}

unsigned int FM_FocalFrames_drawn(void)
{
    return drawn_revision;
}

void FM_FocalFrames_setScreenSize(unsigned int width, unsigned int height)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    if (!s || !width || !height || (s->output_width == width && s->output_height == height))
        return;
    set_output(s, width, height);
    scale_collector(s);
    set_viewport(s);
    s->backing_valid = 0;
    __sync_lock_test_and_set(&invalidate_backing, 1);
}

/* VGLIB: nothing draws until the host has laid the screen out at this size. */
static void resized(void *context, unsigned int width, unsigned int height)
{
    (void)context;
    FM_FocalFrames_setScreenSize(width, height);
}

/* VGLIB can take the atlas's read lock between inserts, before UILIB
 * announces the completed job. Check the atlas as well as that notification
 * so a complete batch cannot present estimates from an older layout. */
static int layout_glyphs_changed(const struct FM_FocalRenderStorage *s)
{
    return s->glyph_arrivals != s->layout_arrivals ||
        s->glyphs->count != s->layout_glyph_count ||
        s->glyphs->evictions != s->layout_glyph_evictions;
}

/* Until the held frame's wait ends or the posted job's start is due, the
 * nearer; 0 once one has passed, ~0u with neither ahead. */
static unsigned int glyph_deadline_ms(const struct FM_FocalRenderStorage *s, unsigned int now)
{
    return FM_FocalGlyphWait_deadline(&s->glyph_wait, now, FOCAL_LOAD_ACQUIRE(&s->glyph_hold_waiting) != 0,
                                    FM_PostDeadline_left(&s->glyph_post, now, FM_FOCAL_GLYPH_JOB_RUN_MS));
}

int FM_FocalFrames_assetsArrived(void)
{
    const struct FM_FocalRenderStorage *s = session_render_storage;
    /* The wake a blank-glyph frame armed for a deadline: build it again,
     * which ends the wait late or fails a job that never started
     * (FM_FocalGlyphWait_blank). */
    if (s && s->glyph_wait.active && glyph_deadline_ms(s, FM_FocalHost_timestampMs()) == 0)
        FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
    return s && (s->refresh_opening_metrics || layout_glyphs_changed(s));
}

/* Glyphs that arrived since the last layout: text measured with estimates
 * lays out again, and drawing repaints what it drew blank. */
int FM_FocalFrames_layoutBegin(void)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    int relayout = 0;
    if (s->error) return s->error;
    if (s->refresh_opening_metrics || layout_glyphs_changed(s)) {
        s->layout_arrivals = s->glyph_arrivals;
        s->layout_glyph_count = s->glyphs->count;
        s->layout_glyph_evictions = s->glyphs->evictions;
        /* Letters that were refused came: they were laid out without a width and drawn as nothing. */
        const unsigned int came = FOCAL_EXCHANGE(&s->glyph_refusals.came, 0u);
        relayout = s->refresh_opening_metrics || came ? 2 : s->collector.missing != 0;
        s->refresh_opening_metrics = 0;
        s->collector.missing = 0;
        /* A retained frame can contain both missing ink and text laid out
         * with estimated advances. Normal relayout and redraw_blank_layers()
         * already emit exact layer damage; only an overflow needs full repaint. */
        if (s->blank_layer_overflow || came) FM_FocalFrames_invalidate();
        if (relayout || s->glyphs_pending) FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
    }
    return relayout;
}

int FM_FocalFrames_layoutEnd(const struct FM_FocalLayout *layout)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    s->layout_width = (unsigned int)layout->tree->layers[0].model.width;
    s->layout_height = (unsigned int)layout->tree->layers[0].model.height;
    if (x70_glyph_wants_pending(&s->layout_wants) || prefetch_pending(s) ||
        FM_FocalGlyphRefusals_laidOut(&s->glyph_refusals, FM_FocalHost_timestampMs())) queue_glyph_job(s);
    return s->error;
}

int FM_FocalFrames_animating(void)
{
    const struct FM_FocalRenderStorage *s = session_render_storage;
    return s && s->plan_pending && !s->error;
}

static int create(void *context)
{
    int result;
    (void)context;
    /* On-demand opening gets here after EGL has initialized its native
     * command buffer. Allocate the renderer only once EGL owns that storage. */
    if (!session_render_storage) {
        result = create_storage();
        if (result) return result < 0 ? result : FM_FOCAL_ERROR_SPARE_MEMORY;
    }
    struct FM_FocalRenderStorage *s = session_render_storage;
    s->backing_valid = 0;
    s->release_page_artwork = 0;
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    /* The pixels went back when the last GL session closed (retire_atlas_pixels):
     * this storage is on its way out. Fail like a refused lease; the next
     * MENU opens the page on new storage. */
    if (!s->glyphs->pages) {
        s->error = FM_FOCAL_ERROR_SPARE_MEMORY;
        return s->error;
    }
#endif
    set_viewport(s);
    x70_vectors_init(&s->vectors, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_ALPHA8);
    if (Focal_LayerGL_create(&s->gl)) {
        s->error = FM_FOCAL_ERROR_LAYER_GL_CREATE;
        return s->error;
    }
    s->gl.between_uploads = between_work;
    {
        struct Focal_AssetWork work;
        Focal_AssetWork_begin(&work, FM_FocalHost_timestampMs, FM_FocalHost_wait);
        result = Focal_prepareLayoutVectors(&s->frame_planned, &s->vectors, FM_FocalHost__scene.artwork,
                                              Focal_AssetWork_yield, &work);
        Focal_AssetWork_end(&work);
        s->plan_pending = 0;
        if (result) return FM_FOCAL_ERROR_VECTOR_PREPARE;
    }
    /* Upload the glyph atlas. The built frame is submitted only by
     * FM_FocalRenderer_submit, after its artwork is prepared. */
    Focal_LayerGL_prepare(&s->gl, s->glyphs);
    return 0;
}

static void measure_damage(struct FM_FocalRenderStorage *s, struct Focal_LayerTree *tree);

static void redraw_blank_layers(struct FM_FocalRenderStorage *s, struct Focal_LayerTree *tree);

/* A held frame also releases the atlas. Resume a writer blocked on that
 * frame just as we would after a submitted draw. */
static void finish_glyph_frame(struct FM_FocalRenderStorage *s)
{
    s->glyph_frame_open = 0;
    x70_glyphs_frame_end(s->glyphs);
    if (__sync_lock_test_and_set(&s->glyph_job_busy, 0) ||
        x70_glyph_wants_pending(&s->draw_wants))
        queue_glyph_job(s);
}

static void accumulate_band_damage(struct FM_FocalRenderStorage *s);

static void finish_draw(void *context);

int FM_FocalRenderer_build(void *context, struct FM_GLDamage *damage)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    const struct FM_FocalLayout *layout;
    struct Focal_LayerTree *tree;
    (void)context;
    if (!(layout = FM_FocalHost_claimDraw())) return 1;
    if (s->refresh_opening_metrics) {
        FM_FocalHost_releaseDraw();
        return 1;
    }
    tree = layout->tree;
    /* The display changed size and this layout is for the old one. The next
     * layout asks for its own frame. */
    if (s->layout_width != s->width || s->layout_height != s->height) {
        FM_FocalHost_releaseDraw();
        return 1;
    }
    /* A request from animation or layout can arrive while UILIB is still
     * working on the held frame. Let the font job publish a batch before
     * building the same glyphs again. */
    if (s->glyph_wait.active && !s->error &&
        s->glyph_wait.revision == FM_FocalHost_contentRevision() &&
        s->glyph_wait.opening == layout->opening &&
        s->held_glyph_arrivals == s->glyph_arrivals &&
        FOCAL_LOAD_ACQUIRE(&s->glyph_hold_waiting) &&
        FM_FocalGlyphWait_holding(&s->glyph_wait, FM_FocalHost_timestampMs())) {
        FM_FocalHost_releaseDraw();
        return 1;
    }
    s->frame_width = s->layout_width;
    s->frame_height = s->layout_height;
    /* The glyph job is mid-insert: build once it is done (no frame waits
     * longer than one insertion). */
    if (!x70_glyphs_frame_begin(s->glyphs)) {
        FOCAL_STORE_RELEASE(&s->glyph_hold_waiting, 1u);
        FM_FocalHost_releaseDraw();
        queue_glyph_job(s);
        return 1;
    }
    s->glyph_frame_open = 1;
    /* A rejected build advances the atlas frame serial too. Keep the
     * submitted working set protected across every rejected build. */
    x70_glyphs_mark_pages(s->glyphs, s->visible_glyph_pages);
    unsigned int arrivals = s->glyph_arrivals;
    /* Fresh glyphs can change the size and placement of text. Give layout
     * the real metrics before presenting a batch made from estimated ones. */
    if ((s->collector.missing || FOCAL_LOAD_ACQUIRE(&s->glyph_refusals.came)) &&
        layout_glyphs_changed(s) && !s->error) {
        x70_glyphs_read_end(s->glyphs);
        finish_glyph_frame(s);
        FM_FocalHost_releaseDraw();
        FM_FocalHost_schedule();
        return 1;
    }
    /* Glyphs drawn blank arrived, or images that drew nothing are prepared
     * a few per frame: draw again only the layers that drew them blank. */
    if ((s->glyphs_pending && arrivals != s->blank_arrivals) || s->drew_blank_images)
        redraw_blank_layers(s, tree);
    FM_FOCAL_OBSERVE(draw_begin);
    /* A shown display that has yet to flip shows stock's buffer: its first
     * frame needs damage to be exported at all, changed or not. A hidden draw
     * never flips and keeps what the last one drew. A new context, a new app
     * and a new size clear backing_valid themselves, and a discarded export
     * asks for it here. */
    const int first_frame = !FM_GLDisplay_hidden(&FM_FocalRenderer_display) &&
        FM_GLDisplay_stats(&FM_FocalRenderer_display)->flips == 0;
    if (first_frame || __sync_lock_test_and_set(&invalidate_backing, 0))
        s->backing_valid = 0;
    /* The frame after closing releases page artwork, and draws only if an
     * app opened again since. */
    s->frame_active = !__sync_lock_test_and_set(&s->release_page_artwork, 0) ||
        (layout->app && !s->app_closing);
    FM_FocalHost_drawStage(FM_FOCAL_STAGE_DAMAGE);
    measure_damage(s, tree);
    const unsigned int repaint_panel = FOCAL_EXCHANGE(&panel_repaint, 0u);
    if (repaint_panel) {
        s->damage = (struct FM_GLDamage){.right = (int)s->frame_width, .bottom = (int)s->frame_height,
                                         .opaque = 1};
        s->damage.count = 0;
    }
    s->frame_has_damage = s->damage.right > s->damage.left && s->damage.bottom > s->damage.top;
    s->frame_revision = layout->revision;
    s->pass = layout->pass;
    s->frame_opening = layout->opening;
    /* Entering a root directly has no transition clock to hold its first frame. */
    s->opening_frame = s->pass->waiting || !s->has_drawn_opening ||
                       s->frame_opening != s->drawn_opening;
    s->frame_plan_pending = s->plan_pending;
    s->frame_planned = s->planned;
    /* Nothing on screen changed since the last drawn frame, whose batch still
     * describes the tree: no batch is built and nothing is drawn. Submission
     * still runs, so the frame is acknowledged and a presentation clock
     * waiting for it starts. Held frames leave their damage for this one. */
    const int unchanged = s->batch_current && s->backing_valid && !s->frame_has_damage &&
        !repaint_panel && !s->gl.blank_glyphs;
    s->batch_current = 0;
    if (s->frame_active && !s->error && unchanged) {
        Focal_LayerTree_drawnUnchanged(tree);
        s->batch_current = 1;
    }
    else if (s->frame_active && !s->error) {
        FM_FocalHost_drawStage(FM_FOCAL_STAGE_BUILD);
        FM_FOCAL_OBSERVE(build_start);
        s->gl.glyph_wants = &s->draw_wants;
        /* Collected again only when a layer's content changed. */
        if (Focal_collectRetainedVectors(&s->frame_vectors.retained, tree, s->collector.scale_x,
                                         s->collector.scale_y) < 0 ||
            Focal_LayerGL_build(&s->gl, tree, s->frame_width, s->frame_height,
                               s->glyphs, 0))
            s->error = FM_FOCAL_ERROR_LAYER_GL_BUILD;
        Focal_unfitLabelsLastBuild = s->gl.unfit_texts;
        /* The batch already resolved transforms and scissor rectangles. Its
         * emitted images are exactly the ones this frame can expose. */
        Focal_vectorListBegin(&s->frame_vectors.visible);
        for (unsigned int i = 0; i < s->gl.image_count && !s->error; ++i)
            if (Focal_vectorListAdd(&s->frame_vectors.visible, s->gl.images[i].id,
                                    s->gl.images[i].height, s->gl.images[i].width,
                                    s->gl.images[i].paint_set))
                s->error = FM_FOCAL_ERROR_LAYER_GL_BUILD;
        /* Until a submission prepares them: a frame can be built and held. */
        s->frame_vectors_changed |= Focal_vectorListChanged(&s->frame_vectors.visible);
        FM_FocalRenderer_glyphFrameProbe[1] = s->gl.blank_glyphs;
        FM_FocalRenderer_glyphFrameProbe[2] = s->glyphs->count;
        FM_FocalRenderer_glyphFrameProbe[3] = s->glyphs->evictions;
        FM_FocalRenderer_glyphFrameProbe[4] = s->glyph_full_count;
        ++FM_FocalRenderer_glyphFrameProbe[0];
        FM_FOCAL_OBSERVE(build_end);
        /* Keep the current scanout while UILIB prepares this frame's
         * glyphs. A complete batch can replace it. Past the wait (stock
         * can keep UILIB for seconds, as in a capture), the frame draws
         * with them blank and their layers draw again when they arrive. */
        if (!s->error && s->gl.blank_glyphs) {
            /* The clock is read after the post it is compared with: UILIB
             * can post between an earlier read and the load (kit 152). */
            struct FM_PostDeadline job = {FOCAL_LOAD_ACQUIRE(&s->glyph_post.state), 0u};
            const unsigned int now = FM_FocalHost_timestampMs();
            const unsigned int waited = FM_PostDeadline_waited(&job, now);
            /* An emptied atlas (repack_atlas) misses the whole screen: the
             * picture shown stays, with a wait of its own, until it is back. */
            if (FOCAL_LOAD_ACQUIRE(&s->repack_hold) == 2u) {
                s->repack_hold = 1;
                s->glyph_wait.active = 0;
            }
            const enum FM_FocalGlyphWaitAction wait = FM_FocalGlyphWait_blank(
                &s->glyph_wait, now, FM_FocalHost_contentRevision(), s->frame_opening,
                FM_FocalDisplay_generation(), waited);
            if (wait == FM_FOCAL_GLYPH_WAIT_JOB_NOT_RUN) {
                s->error = FM_FOCAL_ERROR_GLYPH_JOB_NOT_RUN;
                /* Bits 0..15: ms since the post (saturating); 16..31: owner generation. */
                FM_FocalHostProvider_text("FocalUI glyph job not run",
                    (waited > 0xffffu ? 0xffffu : waited) | FM_FocalDisplay_generation() << 16);
                FM_FocalHost_schedule();
            }
            const int touched = FM_FocalHost_touchWantsFrame();
            const int moving = !s->opening_frame && FM_FocalHost_motionActive() && !(s->repack_hold && !touched);
            if (wait == FM_FOCAL_GLYPH_WAIT_HOLD &&
                FM_FocalGlyphWait_holdMoving(&s->glyph_wait, now, moving, touched)) {
                ++FM_FocalRenderer_glyphFrameProbe[5];
                ++Focal_frameWork.held_frames;
                s->held_glyph_arrivals = arrivals;
                FOCAL_STORE_RELEASE(&s->glyph_hold_waiting, 1u);
                if (repaint_panel) FOCAL_STORE_RELEASE(&panel_repaint, 1u);
                x70_glyphs_read_end(s->glyphs);
                finish_glyph_frame(s);
                FM_FOCAL_OBSERVE(draw_end);
                FM_FocalHost_releaseDraw();
                if (!FOCAL_LOAD_ACQUIRE(&s->glyph_job_posted))
                    FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
                /* A job that never starts brings no frame: look again at
                 * the nearer deadline. */
                else (void)FM_FocalHostProvider_wakeAfter(glyph_deadline_ms(s, now),
                                                           FM_FocalHost_schedule);
                return 1;
            }
            /* A late frame draws with blanks. Resume animation and leave
             * only the posted job's own deadline armed. */
            FOCAL_STORE_RELEASE(&s->glyph_hold_waiting, 0u);
            if (wait == FM_FOCAL_GLYPH_WAIT_LATE) {
                FM_FocalRenderer_glyphLate[0] = FM_FOCAL_ERROR_GLYPH_LATE;
                FM_FocalRenderer_glyphLate[1] = (int)now;
                ++FM_FocalRenderer_glyphLate[2];
                /* Blank glyphs, glyphs the atlas had no room for, the job's
                 * posted and busy states and its arrivals (kit 134 Q); bits 12..15:
                 * glyphs stock refused. */
                FM_FocalHostProvider_text("FocalUI glyph wait",
                    (s->gl.blank_glyphs & 0xffu) | (s->glyph_full_count & 0xfu) << 8 |
                    (FM_FocalRenderer_glyphsRefused > 15u ? 15u : FM_FocalRenderer_glyphsRefused) << 12 |
                    (FOCAL_LOAD_ACQUIRE(&s->glyph_job_posted) & 3u) << 16 |
                    (s->glyph_job_busy & 1u) << 18 | (arrivals & 0xffu) << 24);
            }
            /* Drawn blank while the job is still to start: its deadline
             * must still be checked. */
            if (FM_PostDeadline_waiting(&s->glyph_post) && !s->error)
                (void)FM_FocalHostProvider_wakeAfter(glyph_deadline_ms(s, now),
                                                      FM_FocalHost_schedule);
        } else if (s->glyph_wait.active) {
            /* Navigation can replace a held frame before its job runs. */
            FOCAL_STORE_RELEASE(&s->glyph_hold_waiting, 0u);
            s->glyph_wait.active = 0;
            if (!s->error && s->opening_frame) {
                /* An estimated width can survive in Clay's cache or a
                 * retained layer even when all visible glyphs now exist.
                 * Give the opening presentation one fresh layout. */
                s->refresh_opening_metrics = 1;
                if (repaint_panel) FOCAL_STORE_RELEASE(&panel_repaint, 1u);
                x70_glyphs_read_end(s->glyphs);
                finish_glyph_frame(s);
                FM_FOCAL_OBSERVE(draw_end);
                FM_FocalHost_releaseDraw();
                FM_FocalHost_schedule();
                return 1;
            }
        }
        if (!s->error) {
            if (s->band_count) accumulate_band_damage(s);
            Focal_LayerTree_drawn(tree, s->frame_width, s->frame_height);
            s->batch_current = 1;
            x70_glyphs_mark_pages(s->glyphs, s->gl.glyph_pages);
            s->glyphs_pending = s->gl.blank_layer_count != 0;
            FM_FocalRenderer_unfitLabels += s->gl.unfit_texts;
            s->blank_arrivals = arrivals;
        }
    }
    x70_glyphs_read_end(s->glyphs);
    /* GL validates prepare_draw's rectangle before submission. Submission
     * replaces it with the measured damage, including an empty frame. */
    *damage = (struct FM_GLDamage){.right = (int)s->output_width,
                                   .bottom = (int)s->output_height};
    s->frame_damage = damage;
    FM_FocalHost_releaseDraw();
    return 0;
}

/* Release the atlas after a held frame or after upload and draw. A job that
 * found the atlas busy can retry once the frame no longer owns its pages. */
static void finish_draw(void *context)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    (void)context;
    if (s->glyph_frame_open) finish_glyph_frame(s);
    FM_FOCAL_OBSERVE(draw_end);
}

/* Damage is what the tree changed since the color backing last drew,
 * including frames held undrawn. An invalid backing repaints the whole
 * screen. */
static void measure_damage(struct FM_FocalRenderStorage *s, struct Focal_LayerTree *tree)
{
    struct FM_Rect bounds;
    unsigned int i;
    s->damage = (struct FM_GLDamage){0};
    if (!s->backing_valid) {
        s->held_damage_count = 0;
        s->damage = (struct FM_GLDamage){
            .left = 0, .top = 0, .right = (int)s->frame_width, .bottom = (int)s->frame_height,
        };
        return;
    }
    const unsigned int held = s->band_count ? 0 : s->held_damage_count;
    for (i = 0; i < held; ++i) s->damage.rectangles[i] = FM_Rect_fromBox(s->held_damage[i]);
    s->damage.count = Focal_LayerTree_damage(tree, (int)s->frame_width, (int)s->frame_height,
                                             s->damage.rectangles, held, FM_GL_DAMAGE_RECTS);
    bounds = FM_Rects_bounds(s->damage.rectangles, s->damage.count);
    s->damage.left = bounds.left;
    s->damage.top = bounds.top;
    s->damage.right = bounds.right;
    s->damage.bottom = bounds.bottom;
}

/* What this frame drew blank, for the frame its assets arrive in. */
static void remember_blank_layers(struct FM_FocalRenderStorage *s)
{
    s->blank_layer_count = s->gl.blank_layer_count;
    s->blank_layer_overflow = s->gl.blank_layer_overflow;
    memcpy(s->blank_layers, s->gl.blank_layers, s->blank_layer_count * sizeof s->blank_layers[0]);
}

static void redraw_blank_layers(struct FM_FocalRenderStorage *s, struct Focal_LayerTree *tree)
{
    if (s->blank_layer_overflow) {
        ++FM_FocalRenderer_blankLayerOverflows;
        s->backing_valid = 0;
        return;
    }
    for (unsigned int i = 0; i < s->blank_layer_count; ++i)
        Focal_Layer_redraw(tree, s->blank_layers[i]);
}

static unsigned int band_layout_row(const struct FM_FocalRenderStorage *s, unsigned int band)
{
    return s->frame_height * band / s->band_count;
}

static void accumulate_band_damage(struct FM_FocalRenderStorage *s)
{
    const struct FM_Rect bounds = {
        s->damage.left, s->damage.top, s->damage.right, s->damage.bottom,
    };
    const struct FM_Rect *rects = s->damage.count ? s->damage.rectangles : &bounds;
    const unsigned int count = s->damage.count ? s->damage.count : 1u;
    /* The export engine copies whole tile rows. Round outward in physical
     * space and repaint their entire width from the current batch. */
    for (unsigned int band = 0; band < s->band_count; ++band) {
        struct band_damage *pending = &s->pending_bands[band];
        const int first = (int)band_layout_row(s, band);
        const int last = (int)band_layout_row(s, band + 1u);
        const unsigned int height = (unsigned int)(last - first);
        int top = last, bottom = first;
        for (unsigned int i = 0; i < count; ++i) {
            const struct FM_Rect *rect = &rects[i];
            if (rect->right <= rect->left || rect->bottom <= rect->top ||
                rect->bottom <= first || rect->top >= last) continue;
            if (rect->top < top) top = rect->top;
            if (rect->bottom > bottom) bottom = rect->bottom;
        }
        if (top >= bottom || !height) continue;
        if (top < first) top = first;
        if (bottom > last) bottom = last;
        const unsigned int tile = height * s->band_alignment;
        const unsigned int first_row = (unsigned int)(top - first) * s->band_rows /
            tile * s->band_alignment;
        const unsigned int end_row =
            ((unsigned int)(bottom - first) * s->band_rows + tile - 1u) / tile * s->band_alignment;
        if (!pending->bottom || first_row < pending->top) pending->top = first_row;
        if (end_row > pending->bottom) pending->bottom = end_row;
    }
}

static void configure_bands(void *context, unsigned int bands, unsigned int rows,
                            unsigned int alignment, int repaint)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    (void)context;
    if (bands > RENDER_BANDS || (bands && (!alignment || !rows || rows % alignment))) {
        s->error = FM_FOCAL_ERROR_LAYER_GL_BUILD;
        return;
    }
    if (s->band_count != bands || s->band_rows != rows || s->band_alignment != alignment) {
        memset(s->pending_bands, 0, sizeof s->pending_bands);
        s->backing_valid = 0;
    }
    if (XPP_GL_EVF_DOUBLE_BUFFER)
        FM_FocalHostProvider_renderViewport(&s->gl.viewport_width, &s->gl.viewport_height);
    if (repaint) s->backing_valid = 0;
    s->band_count = bands;
    s->band_rows = rows;
    s->band_alignment = alignment;
    s->gl.view_scale_width = 0;
}

/* The band's share of the frame's resolve list, scaled to output pixels.
 * Rounded outward with a margin of one layout pixel and one output pixel, so
 * filtered edges of a scaled item stay inside. One rectangle in gives at
 * most one out, so the list always fits. */
static void band_resolve_rows(struct FM_FocalRenderStorage *s, int first, int last,
                              struct band_damage pending, struct FM_GLBandDamage *rows)
{
    const struct FM_GLDamage *frame = &s->band_frame;
    const int height = last - first, width = (int)s->frame_width;
    const int out_width = (int)s->gl.viewport_width, out_rows = (int)s->band_rows;
    unsigned int count = 0;
    rows->resolve = 0;
    if (!s->band_resolve_known || frame->resolve_count > FM_GL_RESOLVE_RECTS) return;
    for (unsigned int i = 0; i < frame->resolve_count; ++i) {
        const struct FM_Rect r = frame->resolve[i];
        int top = r.top - 1 - first, bottom = r.bottom + 1 - first;
        if (top < 0) top = 0;
        if (bottom > height) bottom = height;
        struct FM_Rect out = {
            (r.left - 1) * out_width / width - 1, top * out_rows / height - 1,
            ((r.right + 1) * out_width + width - 1) / width + 1,
            (bottom * out_rows + height - 1) / height + 1,
        };
        if (out.left < 0) out.left = 0;
        if (out.right > out_width) out.right = out_width;
        if (out.top < (int)pending.top) out.top = (int)pending.top;
        if (out.bottom > (int)pending.bottom) out.bottom = (int)pending.bottom;
        if (out.left < out.right && out.top < out.bottom) s->band_resolve[count++] = out;
    }
    rows->resolve = s->band_resolve;
    rows->resolve_count = count;
}

static int draw_band(void *context, unsigned int band, unsigned int viewport_y,
                     struct FM_GLBandDamage *rows)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    struct band_damage pending = s->pending_bands[band];
    (void)context;
    rows->changed = (struct FM_GLBandRows){pending.top, pending.bottom};
    if (rows->missed.bottom) {
        if (!pending.bottom || rows->missed.top < pending.top) pending.top = rows->missed.top;
        if (rows->missed.bottom > pending.bottom) pending.bottom = rows->missed.bottom;
    }
    if (!pending.bottom) return 0;
    const unsigned int first = band_layout_row(s, band);
    const unsigned int last = band_layout_row(s, band + 1u);
    /* Keep the band's geometry and texture interpolation stable across
     * partial replays. The viewport scissor below limits rasterization to
     * the pending physical rows. */
    const struct FM_GLDamage damage = {
        .right = (int)s->frame_width,
        .top = (int)first,
        .bottom = (int)last,
        .opaque = s->band_opaque,
    };
    s->gl.view_scale_width = s->frame_width;
    s->gl.view_band_top = first;
    s->gl.view_band_bottom = last;
    s->gl.viewport_y = viewport_y;
    s->gl.view_band_height = s->band_rows;
    s->gl.view_band_pixel_top = band * s->band_rows;
    s->gl.view_output_height = s->band_count * s->band_rows;
    s->gl.view_scissor_bottom = viewport_y + s->band_rows - pending.bottom;
    s->gl.view_scissor_top = viewport_y + s->band_rows - pending.top;
#if !defined(XPP_GL_EVF_DEFER_CLEAR) || !XPP_GL_EVF_DEFER_CLEAR
    gles_enable(GL_SCISSOR_TEST);
    gles_scissor(0, s->gl.view_scissor_bottom, s->gl.viewport_width,
                 pending.bottom - pending.top);
    gles_clear_color_float(0.0f, 0.0f, 0.0f, s->band_opaque ? 1.0f : 0.0f);
    gles_clear(GL_COLOR_BUFFER_BIT);
    const int clear_band = 0;
#else
    const int clear_band = 1;
#endif
    if (Focal_LayerGLDraw(&s->gl, s->glyphs, &s->band_atlases, s->frame_width, s->frame_height,
                         &damage, clear_band)) {
        s->backing_valid = 0;
        s->error = FM_FOCAL_ERROR_LAYER_GL_DRAW;
        FM_FocalHost_schedule();
        return s->error;
    }
    rows->drawn = (struct FM_GLBandRows){pending.top, pending.bottom};
    band_resolve_rows(s, (int)first, (int)last, pending, rows);
    return 1;
}

static void frame_drawn(struct FM_FocalRenderStorage *s)
{
    s->held_damage_count = 0;
    remember_blank_layers(s);
    FM_FOCAL_OBSERVE(workload);
    FM_FOCAL_OBSERVE(built);
    s->backing_valid = 1;
    s->visible_glyph_pages = s->gl.glyph_pages;
    if (s->gl.blank_glyphs) ++FM_FocalRenderer_glyphFrameProbe[6];
    else {
        s->glyph_atlas_cleared = 0;
        s->whole_evictions = s->glyphs->evictions;
        s->wanted_full = 0;
        s->repack_hold = 0;
        if (!s->collector.missing) s->atlas_repacked = 0;
    }
    submitted_assets_pending = s->gl.blank_glyphs || s->drew_blank_images;
    s->drawn_opening = s->frame_opening;
    s->has_drawn_opening = 1;
    drawn_revision = s->frame_revision;
    s->presentation_waits = 0;
    FM_FocalHost_frameDrawn(s->pass->sequence);
}

static void bands_queued(void *context)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    (void)context;
    memset(s->pending_bands, 0, sizeof s->pending_bands);
    frame_drawn(s);
}

/* List what the batch covers, once for the frame: for the pixels that still
 * need straight alpha here, and for the draw. */
static void list_covers(struct FM_FocalRenderStorage *s, struct Focal_LayerGLOcclusion *occlusion)
{
    int width = (int)s->frame_width, height = (int)s->frame_height;
    Focal_LayerGL_drawSize(&s->gl, &width, &height);
    Focal_LayerGLOcclusion_init(occlusion, &s->gl, width, height);
    /* The resolve list is in frame coordinates: a scaled output converts the
     * whole damage instead. */
    s->damage.resolve_known = 0;
    s->damage.resolve_count = 0;
    if (s->gl.viewport_scale) return;
    s->damage.opaque = Focal_LayerGL_coversDamageWith(occlusion, &s->gl, width, height, &s->damage);
    if (!s->damage.opaque)
        Focal_LayerGL_resolveDamageWith(occlusion, &s->gl, width, height, &s->damage);
}

/* Why frames were asked for, for the bug report's log and a debugger: frames
 * for more images, sets of images left incomplete, the last image missing. */
FM_FOCAL_SHARED unsigned int FM_FocalRenderer_imageFrames[3];

/* The log names each image once in a row. */
static void note_stalled_images(const struct FM_FocalRenderStorage *s,
                                const struct x70_vector_atlases *atlases)
{
    unsigned int id = 1u; /* Only images no visible layer draws. */
    for (unsigned int i = 0; i < s->gl.image_count; ++i) {
        unsigned int texture;
        if (x70_vector_atlases_find_painted(atlases, s->gl.images[i].id, s->gl.images[i].height,
                                            s->gl.images[i].width, s->gl.images[i].paint_set,
                                            &texture)) continue;
        id = s->gl.images[i].id;
        break;
    }
    ++FM_FocalRenderer_imageFrames[1];
    if (FM_FocalRenderer_imageFrames[2] == id) return;
    FM_FocalRenderer_imageFrames[2] = id;
    FM_FocalHostProvider_text("FocalUI image missing", id);
}

void FM_FocalRenderer_submit(void *context, unsigned int now)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    unsigned int rasterized = x70_vectors_rasterized();
    (void)context;
    (void)now;
    if (!s->frame_active) {
        /* The shooting layer keeps its artwork while the menu is over it:
         * drawing it again took 70 to 200 ms of every close (emulator). */
        if (FM_FocalHost_givenToStock()) Focal_PageVectors_close(&s->page_artwork);
        /* A warm session keeps its batch; drawers' scenes do not stay. */
        Focal_LayerGL_releaseCustom(&s->gl);
        FM_GLDisplay_skipFrame(&FM_FocalRenderer_display);
        return;
    }
    if (s->panel_artwork_dirty) {
        /* The panel's switch can reset the graphics pool the artwork pages
         * live in; their textures are gone while the cache still believes
         * them. Rebuild the page artwork and the icon pages now, before this
         * frame's preparation and draw, and repaint the whole page. */
        s->panel_artwork_dirty = 0;
        Focal_PageVectors_close(&s->page_artwork);
        if (s->vectors.page_size) x70_vectors_destroy(&s->vectors);
        x70_vectors_init(&s->vectors, X70_VECTORS_NATIVE_PAGE, X70_VECTORS_ALPHA8);
        s->damage = (struct FM_GLDamage){.right = (int)s->frame_width, .bottom = (int)s->frame_height,
                                         .opaque = 1};
        s->damage.count = 0;
        s->backing_valid = 0;
        FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
    }
    const int cold = FM_GLDisplay_stats(&FM_FocalRenderer_display)->flips == 0;
    unsigned int icons_pending = 0;
    const int keep = !FM_FocalHost_givenToStock();
    const int images_changed = s->frame_vectors_changed || s->prepared.keep != keep ||
        s->prepared.retained != s->frame_vectors.retained.generation ||
        s->prepared.artwork != FM_Vectors_artworkRevision();
    /* The same images over atlases that have not changed since a
     * preparation that left nothing pending need no preparation. Changed
     * artwork data (FM_Vectors_artworkChanged) changes the atlases. */
    const int prepared = s->prepared.valid && !images_changed &&
        s->prepared.icons == s->vectors.generation &&
        s->prepared.page == s->page_artwork.cache.generation;
    if (!s->error && !prepared) {
        /* The first frame can batch its visible artwork in one pass. Once
         * the display is active, cap new raster work on every submission. */
        struct vector_call call = {.storage = s, .result = -1,
            .icon_budget = cold ? X70_VECTORS_MAX : ICON_FRAME_BUDGET, .keep = keep};
        FM_FocalHostProvider_runOnStack(s->vector_stack + sizeof s->vector_stack,
                                prepare_page_vectors_on_stack, &call);
        if (!stack_guard_intact(s->vector_stack)) s->error = FM_FOCAL_ERROR_STACK_GUARD;
        else if (call.result) s->error = FM_FOCAL_ERROR_VECTOR_PREPARE;
        icons_pending = call.missing;
    }
    if (s->frame_plan_pending && !s->frame_has_damage && !s->error) {
        int result = prepare_vectors(s, &s->frame_planned);
        s->plan_pending = 0;
        if (result == FM_FOCAL_ERROR_STACK_GUARD) s->error = result;
    }
    if (x70_vectors_rasterized() != rasterized) FM_FOCAL_OBSERVE(vector_rasterized);
    const struct x70_vector_atlases atlases = {{&s->vectors, &s->page_artwork.cache}};
    struct Focal_LayerGLOcclusion occlusion;
    /* Before the images have their artwork: an image tinted black, an icon's
     * shadow, is still known to be black, so the empty pixels around it are
     * not converted. */
    if (!s->error && !s->band_count) list_covers(s, &occlusion);
    const int blank_images = s->error ? 0 : Focal_LayerGL_resolveImages(&s->gl, &atlases);
    s->drew_blank_images = blank_images != 0;
    s->prepared.valid = !s->error && !icons_pending && !s->drew_blank_images;
    s->prepared.retained = s->frame_vectors.retained.generation;
    s->prepared.icons = s->vectors.generation;
    s->prepared.page = s->page_artwork.cache.generation;
    s->prepared.artwork = FM_Vectors_artworkRevision();
    s->prepared.keep = keep;
    /* A frame that changes nothing builds no list. */
    s->frame_vectors_changed = 0;
    const int more_images = Focal_ImageProgress_ask(&s->image_progress,
        (unsigned int)blank_images, icons_pending, images_changed) ||
        /* A failed cell waits for memory that nothing announces. */
        (blank_images && FM_FocalHost__scene.artwork->keep_failed_missing);
    if (more_images) {
        ++FM_FocalRenderer_imageFrames[0];
        FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
    } else if (icons_pending || blank_images) note_stalled_images(s, &atlases);
    if (s->drew_blank_images && more_images) {
        if (s->opening_frame && s->presentation_waits < PRESENTATION_ASSET_WAITS) {
            /* An opening popup or page is held for its icons, as for its
             * glyphs. Its tree changes are recorded as drawn, so the next
             * frame repaints this frame's damage with its own. */
            ++s->presentation_waits;
            ++Focal_frameWork.held_frames;
            remember_blank_layers(s);
            if (!s->band_count) {
                for (unsigned int i = 0; i < s->damage.count; ++i)
                    FM_Rect_toBox(s->held_damage[i], s->damage.rectangles[i]);
                s->held_damage_count = s->damage.count;
                /* Damage without rectangles is its bounds: a panel repaint. */
                if (!s->damage.count && s->frame_has_damage) {
                    FM_Rect_toBox(s->held_damage[0], (struct FM_Rect){
                        s->damage.left, s->damage.top, s->damage.right, s->damage.bottom});
                    s->held_damage_count = 1;
                }
            }
            FM_GLDisplay_deferFrame(&FM_FocalRenderer_display);
            return;
        }
    }
    if (!s->error && s->pass->waiting)
        Focal_LayerGL_prepare(&s->gl, s->glyphs);
    if (!s->error) {
        if (s->band_count) {
            const struct FM_GLDamage page = {
                .right = (int)s->frame_width, .bottom = (int)s->frame_height,
            };
            const int opaque = Focal_LayerGL_coversDamage(&s->gl, s->frame_width,
                                                         s->frame_height, &page);
            if (!s->backing_valid || s->band_opaque != opaque)
                for (unsigned int band = 0; band < s->band_count; ++band)
                    s->pending_bands[band] = (struct band_damage){0, s->band_rows};
            s->band_opaque = opaque;
            s->damage.opaque = opaque;
            s->band_frame = page;
            s->band_resolve_known = !opaque &&
                Focal_LayerGL_resolveDamage(&s->gl, s->frame_width, s->frame_height, &s->band_frame);
            s->band_atlases = atlases;
            *s->frame_damage = s->damage;
            return;
        }
        s->error = Focal_LayerGLRepaint(&s->gl, s->glyphs, &atlases, &occlusion, s->frame_width,
                                        s->frame_height, &s->damage) ? FM_FOCAL_ERROR_LAYER_GL_DRAW : 0;
    }
    if (!s->error) {
        output_damage(s, s->frame_damage);
        frame_drawn(s);
    } else {
        s->backing_valid = 0;
        FM_FocalHost_schedule();
        FM_GLDisplay_deferFrame(&FM_FocalRenderer_display);
    }
}

/* The drawn rectangles of the frame being exported. A band frame resolves
 * nothing here. */
static unsigned int painted(void *context, unsigned int tile,
                            struct FM_Rect out[FM_GL_PAINTED_RECTS])
{
    const struct FM_FocalRenderStorage *s = session_render_storage;
    (void)context;
    if (!s || s->band_count || s->error) return FM_GL_PAINTED_RECTS + 1u;
    return Focal_LayerGL_painted(&s->gl, tile, out);
}

static void initialized(void *context) { (void)context; FM_FocalHost_schedule(); }
/* An idle menu has no other step to find the failure in: the next key would be
 * taken by an app that no longer shows. */
static void display_failed(void *context)
{
    (void)context;
    latch_display_errors(FM_GLDisplay_stats(&FM_FocalRenderer_display));
    FM_FocalHost_schedule();
}

static void presented(void *context)
{
    (void)context;
    FM_FocalRenderer_presentedAssetsPending = submitted_assets_pending;
    FM_FocalHost_framePresented(FM_FocalHost_timestampMs());
    FM_FOCAL_OBSERVE(presented);
}

static void after_present(void *context)
{
    (void)context;
    FM_FocalHost_presented();
}

static void frame_event(void *context, enum FM_GLFrameEvent event)
{
    (void)context;
    FM_FOCAL_OBSERVE(gl_event, context, event);
    if (event == FM_GL_OUTPUT_BOUNDARY) FM_FocalHost__clockBoundary();
    if (event == FM_GL_GPU_DONE || event == FM_GL_EMPTY_FRAME ||
        event == FM_GL_LIST_IRQ || event == FM_GL_COPY_IRQ)
        FM_FocalHost_gpuProgress();
    if (event == FM_GL_OUTPUT_BOUNDARY) {
        /* A held frame cannot advance until the glyph job or its deadline
         * wakes us. Posting animation ticks meanwhile can fill the camera's
         * UI queue during a film preview. Touch still needs its deadlines. */
        const struct FM_FocalRenderStorage *s = FOCAL_LOAD_ACQUIRE(&session_render_storage);
        if (!s || !FOCAL_LOAD_ACQUIRE(&s->glyph_hold_waiting) ||
            !FOCAL_LOAD_ACQUIRE(&s->glyph_job_posted) || FM_FocalHost_touchWantsFrame())
            FM_FocalHost_outputBoundary();
    }
}

/* GL is gone: nothing draws from the atlas any more. Where its pixels are
 * leased from stock's pool, give them back now, in the task and mode GL closes
 * in, rather than leaving the lease to a later step that stock's next mode
 * (PLAY) may refuse. Never waits: a glyph user that is still active keeps the
 * pixels, and release_storage gives them back later. */
static void retire_atlas_pixels(struct FM_FocalRenderStorage *s)
{
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    unsigned char (*pages)[X70_GLYPHS_PAGE_BYTES] = s->glyphs->pages;
    if (!FM_FocalHost__onDemand() || !pages || !x70_glyphs_retire(s->glyphs)) return;
    s->glyphs->pages = 0;
    FM_FocalHostProvider_release(pages);
#else
    (void)s;
#endif
}

static void destroy(void *context)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    (void)context;
    if (!s) return;
    Focal_LayerGL_destroy(&s->gl);
    Focal_LayerGL_releaseStorage(&s->gl);
    Focal_LayerGL_init(&s->gl);
    Focal_LayerGL_setAllocator(&s->gl, FM_FocalHostProvider_allocate, FM_FocalHostProvider_free);
    x70_vectors_destroy(&s->vectors);
    Focal_PageVectors_close(&s->page_artwork);
    s->release_page_artwork = 0;
    /* The frame GL was drawing, if any, ends with it. */
    if (s->glyph_frame_open) {
        s->glyph_frame_open = 0;
        x70_glyphs_frame_end(s->glyphs);
    }
    retire_atlas_pixels(s);
}

void FM_FocalFrames_closing(void)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    if (!s) return;
    /* The host has released the display. Queue cleanup on VGLIB with its
     * context current; the icon cache and retained color backing stay
     * resident. */
    __sync_lock_test_and_set(&s->app_closing, 1);
    __sync_lock_test_and_set(&s->release_page_artwork, 1);
    FM_GLDisplay_requestFrame(&FM_FocalRenderer_display);
}

/* Called after GL is released and toolkit records are gone. No view cleanup
 * belongs here: the private EGL context may already be unavailable. */
int FM_FocalFrames_releaseStorage(void)
{
    struct FM_FocalRenderStorage *s = session_render_storage;
    if (!s) return 0;
    __sync_lock_test_and_set(&s->release_requested, 1);
    if (__sync_val_compare_and_swap(&s->glyph_job_posted, 0, 0)) return 1;
    if (!__sync_bool_compare_and_swap(&session_render_storage, s, 0)) return 1;
    drawn_revision = 0;
    Focal_LayerGL_releaseStorage(&s->gl);
#ifdef X70_GLYPHS_EXTERNAL_PAGES
    FM_FocalHostProvider_release(s->glyphs->pages);
#endif
    FM_FocalHostProvider_release(s->glyphs);
    FM_FocalHostProvider_release(s);
    return 0;
}

static void discarded(void *context)
{
    (void)context;
    FM_FocalFrames_invalidate();
}

static const struct FM_GLView renderer_view = {
    .create = create, .draw = FM_FocalRenderer_submit, .destroy = destroy, .display_failed = display_failed,
    .initialized = initialized,
    .presented = presented, .after_present = after_present,
    .prepare_draw = FM_FocalRenderer_build, .finish_draw = finish_draw,
    .discarded = discarded,
    .configure_bands = configure_bands, .draw_band = draw_band,
    .bands_queued = bands_queued,
    .panel_changed = panel_changed,
    .resized = resized,
    .frame_event = frame_event, .premultiplied_alpha = 1,
    .painted = painted};
