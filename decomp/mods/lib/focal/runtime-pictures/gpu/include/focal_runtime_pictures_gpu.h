#ifndef FOCAL_RUNTIME_PICTURES_GPU_H
#define FOCAL_RUNTIME_PICTURES_GPU_H

/* A presenter for the pictures frames provider (focal_runtime_pictures.h)
 * that draws the page with the body's graphics unit. The batch the
 * provider builds is submitted by Focal's GL renderer (focal_layer_gl.h)
 * in a kept GLES session (fm_gpu_session.h), onto the output stock
 * composes, after stock's own painting of it: the page is drawn again in
 * every composition while it is shown, on stock's composing task, and no
 * picture of the page exists.
 *
 * What the page draws from becomes textures in the session's context: the
 * shape atlas and the baked glyph pages (by the renderer), and the artwork's
 * atlas pages (here, again after every frame the provider builds, because a
 * layout may have added cells).
 *
 * The session's stack is the image's own memory. A session is closed when
 * its page is hidden, unless the owner lets it be kept
 * (Focal_RuntimePicturesGpu_keep): then it rests (FM_GpuSession_rest) with
 * the renderer's GL objects and the artwork's textures, the next page's
 * batch takes them at its first draw, and only what changed is sent again.
 * When any call of the session fails, the presenter says so
 * (failed) and the provider paints the page as strips. An output of another
 * size than the page (a viewfinder) is drawn with the page scaled to it. */

#include <stdint.h>
#include "focal_runtime_pictures.h"

extern const struct Focal_RuntimePicturesPresenter Focal_RuntimePicturesGpu_presenter;

/* For checks and emulator runs. */
struct Focal_RuntimePicturesGpuState {
    /* Pages taken, given back, and refused (no stack, session not opened). */
    uint32_t shows, hides, refused;
    /* Frames the provider built, and compositions asked of stock for them. */
    uint32_t frames, composes;
    /* On the composing task: contexts opened and closed, compositions
     * drawn, those drawn scaled to an output of another size, and artwork
     * pages made textures. */
    uint32_t opens, closes, draws, scaled, artwork_uploads;
    /* The last drawn output and the page. */
    uint32_t output_width, output_height, width, height;
    /* The last draw's work (struct Focal_LayerGLWorkload). */
    uint32_t draw_calls, filled_pixels, blended_pixels;
    /* The session's state (enum FM_GpuSessionState) when last looked at,
     * and the stack bytes its deepest call used. */
    uint32_t session, stack_used;
    /* A session that became unavailable: its step and the EGL and GL
     * errors (struct FM_GpuSessionStats). */
    uint32_t failed_step, failed_egl, failed_gl;
    /* Artwork pages a built frame left as they were: their textures were
     * not made again. */
    uint32_t artwork_kept;
    /* The driver's memory (struct FM_GpuDriverMemory; 0s when the body does
     * not tell): at the last show, the least while a page was presented
     * since then, and after the last hide. */
    uint32_t pool_free_shown, pool_largest_shown, heap_free_shown;
    uint32_t pool_free_least, pool_largest_least, heap_free_least;
    uint32_t pool_free_hidden, pool_largest_hidden, heap_free_hidden;
    /* Pages not taken because the driver's memory was below the demand. */
    uint32_t memory_refused;
    /* Compositions not asked for because stock was not free (asked again a
     * tick later), those not needed because one of stock's own drew the
     * frame first, and passes that could not be posted. */
    uint32_t compose_waits, composes_spared, compose_lost;
    /* Draws that were a frame's first (glyph pages looked at), draws that
     * sent glyph bytes and the bytes sent, and the last batch's quads. */
    uint32_t first_draws, glyph_uploads, glyph_bytes, quads;
    /* The step (enum FM_GpuStep) at which the unit last refused or gave up
     * a page; 0 while it never did. Kept over later pages. */
    uint32_t last_step;
    /* Compositions for an output the batch was not built for: not drawn. */
    uint32_t mismatched;
    /* Hides that left the session resting, shows that took a session that
     * was there (resting, or opened ahead), first draws of a page that
     * took the kept GL objects and those that made new ones. */
    uint32_t rests, resumes, adoptions, creations;
    /* Sessions opened ahead of a page (Focal_RuntimePicturesGpu_warm),
     * those the session refused, those stock was not free for, and kept
     * sessions closed by Focal_RuntimePicturesGpu_drop. */
    uint32_t warms, warm_refused, warm_busy, drops;
    /* Adoptions by the batch that rested with the session: nothing is sent
     * again but what the glyph cache marked changed. */
    uint32_t same_batch;
};

/* The UI task. on: a hidden page's session is kept (it rests) for the next
 * page, until the camera is switched off, the driver's memory falls below
 * FOCAL_RUNTIME_PICTURES_GPU_REST_FLOOR, or Focal_RuntimePicturesGpu_drop.
 * off (the start): every hide closes the session, and a kept one is closed
 * now. The owner turns it off, or drops, before anything that must find
 * the driver without the session (its mod being taken back). */
void Focal_RuntimePicturesGpu_keep(int on);

/* The UI task, while no page is presented and keeping is on: open the
 * session ahead of the first page, in one composition asked of stock now,
 * so that the first page finds a context and a surface. The caller asks
 * only while stock is idle (the composition is one of stock's, made longer
 * by the context's creation). 1 when the composition was asked or a session
 * already rests, 0 when stock was not free for it (nothing was made; come
 * back later), -1 when the unit refuses or keeping is off. */
int Focal_RuntimePicturesGpu_warm(void);

/* The UI task: close a kept session now (nothing of it is left in the
 * driver when this returns). Nothing happens while a page is presented:
 * its hide decides. */
void Focal_RuntimePicturesGpu_drop(void);

/* 1 while a session is kept with no page presented. */
int Focal_RuntimePicturesGpu_kept(void);

/* What a page's session is opened with (struct FM_GpuClient): the pool's
 * largest free piece and the heap's free bytes below which the page is left
 * to the strips, and the pool floor below which an open session gives up.
 * Measured on the X-E5 (section 13): a
 * page's session takes about 0.6 MiB of the pool and 12 KiB of the heap. */
enum {
    FOCAL_RUNTIME_PICTURES_GPU_POOL_BYTES = 2u << 20,
    FOCAL_RUNTIME_PICTURES_GPU_HEAP_BYTES = 128u << 10,
    FOCAL_RUNTIME_PICTURES_GPU_POOL_FLOOR = 512u << 10,
    /* A resting session holds memory for a page that is not shown: it
     * gives way as soon as the pool's largest free piece is below what an
     * open asks for. */
    FOCAL_RUNTIME_PICTURES_GPU_REST_FLOOR = 2u << 20,
};
extern struct Focal_RuntimePicturesGpuState Focal_RuntimePicturesGpu_state;

#endif
