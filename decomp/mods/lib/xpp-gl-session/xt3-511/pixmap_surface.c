/* X-T3 5.11 xpp-gl-session: the private ES context renders into a native pixmap surface, and
 * stock's own GPU surface copy exports the finished frame to the display pixmap.
 *
 * The X-T3 has the X70's EGL stack. The surface is the layout stock's VGLIB pass builds for
 * its own surfaces (0x01104658): a 720x480 native record of selector 1 whose +8 word is the
 * storage the surface renders into, and an eglCreatePixmapSurface over it made with the
 * allocation override set to that storage. The storage is a block of the mods' graphics pool,
 * taken when the session is created and returned when it is destroyed; the pool is uncached,
 * so the GPU and the CPU painter fallback see the same bytes without cache maintenance.
 *
 * Rendering is into the default framebuffer of that surface (no FBO, no texture): row 0 of the
 * storage is the bottom row, in the 8x8 macrotile layout 0xb with 90 tiles per band, the layout
 * the CPU detiler of copy.c reads at a width of 720.
 *
 * Export: while stock's OSD pass holds the EGL lock, xpp_gl_pixmap_export makes the ES context
 * current with this surface, calls stock's eglCopyBuffers (surface to display pixmap), waits
 * for the copy with glFinish and puts stock's VG binding back as it found it.
 *
 * The allocation override (graphics_allocation_override) is one global word: the next 0x8001
 * image mapping takes it as storage, and the free guard of an image mapping leaves a mapping
 * whose storage equals it alone. It is set to this storage only around the creation and the
 * destruction of this surface, under the EGL lock, and the previous value is put back after
 * each. Stock never clears it, so the previous value is whatever its last surface left. */
#include "xpp_gl_session.h"
#include "xpp_gles.h"
#include "x70_lifetime.h"
#include "x70mod.h"
#include <string.h>

extern void *egl_get_proc_address(const char *name);
extern int egl_copy_buffers(unsigned int display, unsigned int surface, unsigned int target);
extern void *graphics_native_create_record(unsigned int display, unsigned int width,
                                           unsigned int height, unsigned int selector);
extern void graphics_native_destroy_record(unsigned int display, void *record);
extern void graphics_set_allocation_override(unsigned int storage);
extern volatile unsigned int graphics_allocation_override;
extern volatile unsigned int vglib_egl_display;
extern int graphics_wait_render_buffer_adapter(unsigned int token, unsigned int display,
                                               unsigned int surface, unsigned int backend,
                                               unsigned int flags);

/* The pixmap surface: XP4_GL_PIXMAP_WIDTH wide (the X-T4's 900-pixel frame on a 912-pixel
 * stride) and as tall as the frame, from the body's target facts. */
#define FM_WIDTH XP4_GL_PIXMAP_WIDTH
#define FM_HEIGHT XP4_GL_FRAME_HEIGHT
#define FM_STORAGE_BYTES (FM_WIDTH * FM_HEIGHT * 4u)
/* The storage start is aligned in the block, which is taken that much larger. */
#define FM_STORAGE_ALIGNMENT 4096u
/* The native record of stock's 720x480 pixmaps and the selector of the configurations that
 * match it (corpus 0x0127c1c0, 0x01104658). */
#define FM_SELECTOR 1u
#define FM_EGL_ES 0x30a0u
#define FM_EGL_PIXMAP_BIT 2u

/* Counters for the camera and the emulator, written only by xpp_gl_pixmap_export and
 * xpp_gl_pixmap_copy_frame: GPU copies that stock accepted, exports that did not run or failed, the
 * last EGL error of a failure and the stage of the last failure (xpp_gl_pixmap_stage). A failed
 * export leaves the pixmap as it was. */
volatile struct xpp_gl_gpu_export_state {
    unsigned int copies, failures, last_egl_error, last_stage;
} xpp_gl_gpu_export_record;

enum xpp_gl_pixmap_stage {
    FM_STAGE_NONE, FM_STAGE_SESSION, FM_STAGE_TARGET, FM_STAGE_BINDING, FM_STAGE_CURRENT,
    FM_STAGE_COPY, FM_STAGE_FINISH, FM_STAGE_RESTORE
};

struct FM_EglApi {
    unsigned int (*display)(unsigned int);
    unsigned int (*initialize)(unsigned int, unsigned int *, unsigned int *);
    unsigned int (*api)(void), (*bind)(unsigned int);
    unsigned int (*choose)(unsigned int, const unsigned int *, unsigned int *, unsigned int, unsigned int *);
    unsigned int (*create)(unsigned int, unsigned int, unsigned int, const unsigned int *);
    unsigned int (*destroy)(unsigned int, unsigned int);
    unsigned int (*surface)(unsigned int, unsigned int, unsigned int, const unsigned int *);
    unsigned int (*destroy_surface)(unsigned int, unsigned int);
    unsigned int (*current)(unsigned int, unsigned int, unsigned int, unsigned int);
    unsigned int (*context)(void), (*current_display)(void), (*current_surface)(unsigned int);
    unsigned int (*error)(void);
};
static struct FM_EglApi FM_egl;
static unsigned int FM_ready;

/* The one pixmap surface: its record, its storage, and the session that owns them. */
static struct {
    unsigned int *record;
    unsigned char *block, *storage;
    struct xpp_gl_session *session;
} FM_pixmap;

static int FM_load(void)
{
    struct FM_EglApi next = {0};
    if (FM_ready) return 0;
#define FM_LOAD(field, name) do { \
    next.field = (__typeof__(next.field))egl_get_proc_address(name); \
    if (!next.field) return XPP_GL_SESSION_EXPORT; \
} while (0)
    FM_LOAD(display, "eglGetDisplay"); FM_LOAD(initialize, "eglInitialize");
    FM_LOAD(api, "eglQueryAPI"); FM_LOAD(bind, "eglBindAPI");
    FM_LOAD(choose, "eglChooseConfig"); FM_LOAD(create, "eglCreateContext");
    FM_LOAD(destroy, "eglDestroyContext"); FM_LOAD(surface, "eglCreatePixmapSurface");
    FM_LOAD(destroy_surface, "eglDestroySurface"); FM_LOAD(current, "eglMakeCurrent");
    FM_LOAD(context, "eglGetCurrentContext"); FM_LOAD(current_display, "eglGetCurrentDisplay");
    FM_LOAD(current_surface, "eglGetCurrentSurface"); FM_LOAD(error, "eglGetError");
#undef FM_LOAD
    if (FM_gles_initialize()) return XPP_GL_SESSION_EXPORT;
    FM_egl = next; FM_ready = 1;
    return 0;
}

static void FM_save(struct xpp_gl_session *s)
{
    s->owner = (struct xpp_gl_binding){FM_egl.api(), FM_egl.current_display(),
        FM_egl.context(), FM_egl.current_surface(0x3059), FM_egl.current_surface(0x305a)};
    s->restore_pending = 1;
}

static int FM_binding_matches(const struct xpp_gl_binding *b)
{
    return FM_egl.api() == b->api && FM_egl.context() == b->context &&
        FM_egl.current_display() == b->display && FM_egl.current_surface(0x3059) == b->draw &&
        FM_egl.current_surface(0x305a) == b->read;
}

/* Release the ES context, bind the saved API and, only when it is not already current as saved,
 * make the saved context current again. Stock's VG context stays current across an ES session
 * (each API keeps its own slot), so the VGLIB pass finds its binding untouched. */
static int FM_restore(struct xpp_gl_session *s)
{
    const struct xpp_gl_binding *b = &s->owner;
    if (!s->restore_pending) return 0;
    if (s->context && FM_egl.context() == s->context &&
        !FM_egl.current(s->display, 0, 0, 0)) goto error;
    if (!FM_egl.bind(b->api)) goto error;
    if (b->context && !FM_binding_matches(b) &&
        !FM_egl.current(b->display, b->draw, b->read, b->context)) goto error;
    if (!FM_binding_matches(b)) goto error;
    s->restore_pending = 0;
    return 0;
error:
    s->egl_error = FM_egl.error();
    return XPP_GL_SESSION_EGL;
}

/* The override holds this storage whenever the ES context is current with the surface: stock's ES
 * driver maps the surface's color buffer at the first draw (not at eglCreatePixmapSurface), and a
 * mapping made while the override held another value rendered into that other storage (the emulator
 * showed the draws landing in stock's own render storage). The previous value is put back after. */
static unsigned int FM_override_enter(void)
{
    unsigned int previous = graphics_allocation_override;
    graphics_set_allocation_override((unsigned int)FM_pixmap.storage);
    return previous;
}

static void FM_override_leave(unsigned int previous)
{
    graphics_set_allocation_override(previous);
}

static int FM_current(struct xpp_gl_session *s, xpp_gl_session_callback callback, void *context)
{
    int result = 0;
    unsigned int previous;
    if (!s || s->active || !s->context || !s->surface || !callback) return XPP_GL_SESSION_STATE;
    if (FM_restore(s)) return XPP_GL_SESSION_EGL;
    FM_save(s); s->active = 1;
    previous = FM_override_enter();
    if (!FM_egl.bind(FM_EGL_ES) || !FM_egl.current(s->display, s->surface, s->surface, s->context)) {
        s->egl_error = FM_egl.error(); result = XPP_GL_SESSION_EGL;
    } else {
        result = callback(context);
        if (FM_egl.context() != s->context) result = XPP_GL_SESSION_STATE;
        else {
            /* XP4_GL_RUN_FINISHES 0: the body's renderer drains GLES around its renders and
             * destroys itself (the X-T4). */
            if (XP4_GL_RUN_FINISHES) gles_finish();
            s->gl_error = gles_get_current_error();
            if (s->gl_error) result = XPP_GL_SESSION_GL;
        }
    }
    FM_override_leave(previous);
    if (FM_restore(s)) result = XPP_GL_SESSION_EGL;
    s->active = 0;
    return result;
}

int xpp_gl_session_run(struct xpp_gl_session *s, xpp_gl_session_callback callback, void *context)
{
    if (!s || s != FM_pixmap.session) return XPP_GL_SESSION_STATE;
    return FM_current(s, callback, context);
}

/* Create or destroy the surface with the allocation override holding its storage. The previous
 * value goes back afterward; the surface is destroyed with the override still ours, so the
 * free guard leaves the storage alone, and stock frees nothing of the pool. */
static unsigned int FM_create_surface(struct xpp_gl_session *s)
{
    unsigned int previous = graphics_allocation_override, surface;
    graphics_set_allocation_override((unsigned int)FM_pixmap.storage);
    surface = FM_egl.surface(s->display, s->configuration, (unsigned int)FM_pixmap.record, 0);
    graphics_set_allocation_override(previous);
    return surface;
}

static unsigned int FM_destroy_surface(struct xpp_gl_session *s)
{
    unsigned int previous = graphics_allocation_override, result;
    graphics_set_allocation_override((unsigned int)FM_pixmap.storage);
    result = FM_egl.destroy_surface(s->display, s->surface);
    graphics_set_allocation_override(previous);
    return result;
}

static void FM_release_storage(void)
{
    if (FM_pixmap.record) graphics_native_destroy_record(0, FM_pixmap.record);
    if (FM_pixmap.block) x70_free(FM_pixmap.block);
    memset(&FM_pixmap, 0, sizeof FM_pixmap);
}

int xpp_gl_session_destroy(struct xpp_gl_session *s)
{
    if (!s || s->active) return XPP_GL_SESSION_STATE;
    if (FM_restore(s)) return XPP_GL_SESSION_EGL;
    if (s->context) {
        if (!FM_egl.destroy(s->display, s->context)) goto error;
        s->context = 0;
    }
    if (s->surface) {
        if (!FM_destroy_surface(s)) goto error;
        s->surface = 0;
    }
    s->display = s->configuration = 0;
    /* XP4_GL_RETAINS_PIXMAP: the storage and its record are kept for the next create. On the
     * X-T3, after playback had run, a reopen could not get them back (XPP_GL_SESSION_BACKING)
     * and the page fell back to stock. */
    if (XP4_GL_RETAINS_PIXMAP) FM_pixmap.session = 0;
    else FM_release_storage();
    return 0;
error:
    s->egl_error = FM_egl.error();
    return XPP_GL_SESSION_EGL;
}

int xpp_gl_session_create(struct xpp_gl_session *s, unsigned int width, unsigned int height)
{
    int result;
    unsigned int *record;
    /* RGBA8888 pixmap surface of selector 1: the configurations of the stock pixmaps' native
     * format (0x01273db8 checks the record against the configuration's selector). */
    const unsigned int attributes[] = {0x3033, FM_EGL_PIXMAP_BIT, 0x3040, 1, 0x3024, 8,
        0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3025, 0, 0x3026, 0, 0x3038};
    const unsigned int context_attributes[] = {0x3098, 1, 0x3ffc, 1, 0x3ffd, 0x50000, 0x3ffe, 0x20000, 0x3038};
    if (!s || s->active || s->restore_pending || s->context || s->surface || FM_pixmap.session)
        return XPP_GL_SESSION_STATE;
    if (width != FM_WIDTH || height != FM_HEIGHT) return XPP_GL_SESSION_SIZE;
    result = FM_load(); if (result) return result;
    memset(s, 0, sizeof *s); s->width = width; s->height = height;
    if (!FM_pixmap.block) {
        FM_pixmap.block = x70_malloc(FM_STORAGE_BYTES + FM_STORAGE_ALIGNMENT);
        if (!FM_pixmap.block) return XPP_GL_SESSION_BACKING;
        FM_pixmap.storage = (unsigned char *)(((unsigned int)FM_pixmap.block + FM_STORAGE_ALIGNMENT - 1u) &
                                              ~(FM_STORAGE_ALIGNMENT - 1u));
    }
    memset(FM_pixmap.storage, 0, FM_STORAGE_BYTES);
    record = FM_pixmap.record ? FM_pixmap.record : graphics_native_create_record(0, width, height, FM_SELECTOR);
    if (!record) { FM_release_storage(); return XPP_GL_SESSION_BACKING; }
    /* The stock allocator does not clear the 0x20-byte record. +8: the storage the surface renders
     * into; +0x1c: the pixmap's pixel buffer, which only an export of this surface to its own
     * record would write, so it is the same storage. */
    record[3] = record[5] = record[6] = 0;
    record[2] = (unsigned int)FM_pixmap.storage;
    record[7] = (unsigned int)FM_pixmap.storage;
    FM_pixmap.record = record;
    FM_pixmap.session = s;
    FM_save(s); s->active = 1;
    s->display = FM_egl.display(0);
    if (!s->display || !FM_egl.initialize(s->display, &s->major, &s->minor) || !FM_egl.bind(FM_EGL_ES) ||
        !FM_egl.choose(s->display, attributes, &s->configuration, 1, &s->configuration_count) ||
        !s->configuration_count || !s->configuration) goto error;
    s->context = FM_egl.create(s->display, s->configuration, 0, context_attributes);
    if (!s->context) goto error;
    s->surface = FM_create_surface(s);
    if (!s->surface) goto error;
    {
        unsigned int previous = FM_override_enter();
        unsigned int current = FM_egl.current(s->display, s->surface, s->surface, s->context);
        FM_override_leave(previous);
        if (!current) goto error;
    }
    s->gl_error = gles_get_current_error();
    result = s->gl_error ? XPP_GL_SESSION_GL : 0;
    goto finish;
error:
    s->egl_error = FM_egl.error(); result = XPP_GL_SESSION_EGL;
finish:
    if (FM_restore(s)) result = XPP_GL_SESSION_EGL;
    s->active = 0;
    if (result) (void)xpp_gl_session_destroy(s);
    return result;
}

/* The drawn frame, from the session's callback after gles_finish: the surface storage, 720
 * pixels wide, 90 tiles to the band. */
int xpp_gl_session_color_backing(struct xpp_gl_session *s, struct xpp_gl_backing *out)
{
    if (!out) return XPP_GL_SESSION_STATE;
    memset(out, 0, sizeof *out);
    if (!s || s != FM_pixmap.session || !s->active || !s->context || !FM_pixmap.storage ||
        !FM_gles_ready() || FM_egl.context() != s->context) return XPP_GL_SESSION_STATE;
    out->cpu = FM_pixmap.storage;
    out->dmp = (unsigned int)FM_pixmap.storage;
    out->width = FM_WIDTH;
    out->height = FM_HEIGHT;
    out->bpp = 4u;
    out->layout = 0xbu;
    return 0;
}

/* Stock queues a resource operation 7 when an ES context lets go of a pixmap surface; the
 * X70's dispatcher refuses that operation without retiring its callbacks, and the X-T3's
 * queue was not checked. This surface needs no such export (the copy to the display pixmap is
 * explicit and finished by glFinish), so the call at 0x0126c95c, inside stock's "prepare the
 * current API" of the ES release, answers success for this surface and runs stock for any
 * other. */
static int FM_unbind_export(unsigned int token, unsigned int display, unsigned int surface,
                            unsigned int backend, unsigned int flags)
{
    if (FM_pixmap.session && surface && surface == FM_pixmap.session->surface) return 1;
    return graphics_wait_render_buffer_adapter(token, display, surface, backend, flags);
}
FM_HOOK_BL(XP4_GL_PIXMAP_UNBIND_CALL, FM_unbind_export);

static int FM_fail(enum xpp_gl_pixmap_stage stage, unsigned int error)
{
    ++xpp_gl_gpu_export_record.failures;
    xpp_gl_gpu_export_record.last_stage = stage;
    xpp_gl_gpu_export_record.last_egl_error = error;
    return 0;
}

/* Stock rounds a pixmap surface's extent up to 16 columns and 8 rows, and its copy moves the rounded
 * extent. A frame of that size is copied as FM_WIDTH x FM_HEIGHT words, no more. */
_Static_assert(FM_WIDTH % 16u == 0 && FM_HEIGHT % 8u == 0, "the copy writes the frame's bytes only");

/* Stock's request for one tiled to linear copy, which its eglCopyBuffers makes too: XP4_GL_COPY_SUBMIT
 * (token, command, 1: wait), 1 when the copy is done; 0 on a body where it is not located. Stock never gives it fewer
 * than 32 rows. */
enum { FM_COPY_FLIP = 1, FM_COPY_WAIT = 1, FM_COPY_ROWS = 8, FM_COPY_ROWS_MIN = 32 };
struct FM_CopyCommand {
    unsigned int source, target, source_format, target_format, control;
    unsigned int source_width, source_rows, target_width, target_rows, linear[3], completion;
};
_Static_assert(sizeof(struct FM_CopyCommand) == 0x34, "stock's copy command");

static int FM_bands_valid(const unsigned int (*bands)[2], unsigned int count)
{
    unsigned int i;
    for (i = 0; i < count; ++i)
        if (bands[i][0] % FM_COPY_ROWS || bands[i][1] % FM_COPY_ROWS || bands[i][1] < FM_COPY_ROWS_MIN ||
            bands[i][1] > FM_HEIGHT || bands[i][0] > FM_HEIGHT - bands[i][1]) return 0;
    return 1;
}

/* Every pixel of the band opaque; the surface's row 0 is the bottom one. */
static void FM_opaque(unsigned int top, unsigned int rows)
{
    if (rows == FM_HEIGHT) gles_disable(0x0c11u); /* GL_SCISSOR_TEST */
    else {
        gles_enable(0x0c11u);
        gles_scissor(0, (int)(FM_HEIGHT - top - rows), (int)FM_WIDTH, (int)rows);
    }
    gles_color_mask(0, 0, 0, 1);
    gles_clear_color_float(0.0f, 0.0f, 0.0f, 1.0f);
    gles_clear(0x4000u); /* GL_COLOR_BUFFER_BIT */
    gles_color_mask(1, 1, 1, 1);
}

/* The bands of the drawn frame, once the GPU has finished it. */
static int FM_copy_bands(struct xpp_gl_session *s, unsigned int pixels, const unsigned int (*bands)[2],
                         unsigned int count)
{
    int (*const submit)(unsigned int, const struct FM_CopyCommand *, unsigned int) =
        (int (*)(unsigned int, const struct FM_CopyCommand *, unsigned int))XP4_GL_COPY_SUBMIT;
    const unsigned int row = FM_WIDTH * 4u;
    unsigned int i;
    for (i = 0; i < count; ++i) {
        const unsigned int top = bands[i][0], rows = bands[i][1];
        const struct FM_CopyCommand command = {
            .source = (unsigned int)FM_pixmap.storage + (FM_HEIGHT - top - rows) * row,
            .target = pixels + top * row, .control = FM_COPY_FLIP,
            .source_width = FM_WIDTH, .source_rows = rows, .target_width = FM_WIDTH, .target_rows = rows,
        };
        if (submit(s->display, &command, FM_COPY_WAIT) != 1) return 0;
    }
    return 1;
}

/* For a body that scans frame buffers of its own. From the session's run callback, after the frame's
 * drawing: the GPU sets every pixel's alpha to 0xff, unless the page shows the live image and
 * keeps its own, then stock's own surface copy writes the
 * frame into `pixels`, FM_STORAGE_BYTES of device memory on a 64-byte boundary: top row first, the
 * stock word order. With bands (first row from the top, rows; multiples of 8, 32 rows at least) only
 * those rows, where the body has stock's copy request. Stock waits for its copy and glFinish follows, so no
 * GPU job is left when this returns. 1 when the copy was made; 0 (recorded) when `pixels` may hold a
 * part of it or nothing. */
int xpp_gl_pixmap_copy_frame(unsigned int *pixels, unsigned int keep_alpha,
                             const unsigned int (*bands)[2], unsigned int count)
{
    static unsigned int target[8]; /* a native record, as stock's display pixmaps have */
    struct xpp_gl_session *s = FM_pixmap.session;
    unsigned int copied, error, i;
    if (!s || !FM_ready || !s->active || !s->context || !s->surface || !FM_pixmap.record ||
        FM_egl.context() != s->context) return FM_fail(FM_STAGE_SESSION, 0);
    memcpy(target, FM_pixmap.record, sizeof target);
    if (target[0] != FM_WIDTH || target[1] != FM_HEIGHT || target[4] != FM_SELECTOR || !pixels ||
        ((unsigned int)pixels & 63u)) return FM_fail(FM_STAGE_TARGET, 0);
    target[2] = target[7] = (unsigned int)pixels;
    if (!XP4_GL_COPY_SUBMIT) count = 0;
    if (!FM_bands_valid(bands, count)) return FM_fail(FM_STAGE_TARGET, 0);
    /* The renderer sets its scissor, clear color and color mask again for every frame. */
    if (!keep_alpha) {
        if (!count) FM_opaque(0, FM_HEIGHT);
        for (i = 0; i < count; ++i) FM_opaque(bands[i][0], bands[i][1]);
    }
    if (count) {
        /* The request does not wait for the drawing, as eglCopyBuffers does. */
        gles_finish();
        copied = (unsigned int)FM_copy_bands(s, (unsigned int)pixels, bands, count);
        error = 0;
    } else {
        copied = (unsigned int)egl_copy_buffers(s->display, s->surface, (unsigned int)target);
        error = copied ? 0 : FM_egl.error();
    }
    /* After a refusal too: the CPU reads the surface next, and its alpha is still being drawn. */
    gles_finish();
    if (!copied) {
        (void)gles_get_current_error();
        return FM_fail(FM_STAGE_COPY, error);
    }
    error = gles_get_current_error();
    if (error) return FM_fail(FM_STAGE_FINISH, error);
    ++xpp_gl_gpu_export_record.copies;
    return 1;
}

/* Stock's OSD pass, holding the EGL lock, has the display pixmap `target` (a native record of
 * 720x480, selector 1, whose +0x1c is its pixel buffer). Copy the finished frame into it with
 * stock's own GPU surface copy. 1 when stock accepted the copy and it finished; 0 when it was not
 * made (nothing was written to the pixmap; the failure is recorded). The VG binding of the pass
 * is restored exactly. */
int xpp_gl_pixmap_export(unsigned int display, const unsigned int *target)
{
    struct xpp_gl_session *s = FM_pixmap.session;
    unsigned int copied = 0, error = 0, previous;
    if (!s || !FM_ready || !s->context || !s->surface || s->active || s->restore_pending ||
        display != s->display || display != vglib_egl_display)
        return FM_fail(FM_STAGE_SESSION, 0);
    if (!target || target[0] != FM_WIDTH || target[1] != FM_HEIGHT || target[4] != FM_SELECTOR ||
        !target[7]) return FM_fail(FM_STAGE_TARGET, 0);
    FM_save(s); s->active = 1;
    previous = FM_override_enter();
    if (!FM_egl.bind(FM_EGL_ES)) { error = FM_egl.error(); FM_fail(FM_STAGE_BINDING, error); goto restore; }
    if (!FM_egl.current(s->display, s->surface, s->surface, s->context)) {
        error = FM_egl.error(); FM_fail(FM_STAGE_CURRENT, error); goto restore;
    }
    if (!egl_copy_buffers(s->display, s->surface, (unsigned int)target)) {
        error = FM_egl.error(); FM_fail(FM_STAGE_COPY, error); goto restore;
    }
    gles_finish();
    error = gles_get_current_error();
    if (error) { FM_fail(FM_STAGE_FINISH, error); goto restore; }
    copied = 1;
restore:
    FM_override_leave(previous);
    if (FM_restore(s)) {
        if (copied) { copied = 0; xpp_gl_gpu_export_record.last_stage = FM_STAGE_RESTORE;
            xpp_gl_gpu_export_record.last_egl_error = s->egl_error; }
        ++xpp_gl_gpu_export_record.failures;
    }
    s->active = 0;
    if (copied) ++xpp_gl_gpu_export_record.copies;
    return (int)copied;
}
