#ifndef XPP_GL_SESSION_H
#define XPP_GL_SESSION_H

/* Synchronous, UI-task-only private ES1 target. Zero-initialize storage.
 * Every operation restores the calling task's EGL binding. The callback may
 * issue GLES commands, but must leave this context current. No presentation
 * or frame acknowledgment is performed. Other tasks/cores are unsupported. */
struct xpp_gl_binding { unsigned int api, display, context, draw, read; };
struct xpp_gl_session {
    unsigned int width, height, display, configuration, context, surface;
    unsigned int framebuffer, texture, major, minor, framebuffer_status, configuration_count;
    /* The last EGL and GL errors seen since create (create clears them).
     * A later successful run or the clean-up after a failure keeps them, so
     * they still name the failure after the session is destroyed. */
    unsigned int active, restore_pending, egl_error, gl_error;
    struct xpp_gl_binding owner;
};
/* Private texture backing returned only while its session is current. `cpu`
 * is the stock driver's CPU mapping; `dmp` is the texture's DMP address. */
struct xpp_gl_backing {
    unsigned char *cpu;
    unsigned int dmp, width, height, bpp, layout;
};
enum xpp_gl_session_result {
    XPP_GL_SESSION_STATE = -1, XPP_GL_SESSION_EXPORT = -2,
    XPP_GL_SESSION_EGL = -3, XPP_GL_SESSION_GL = -4,
    XPP_GL_SESSION_FRAMEBUFFER = -5, XPP_GL_SESSION_SIZE = -6,
    XPP_GL_SESSION_BACKING = -7, XPP_GL_SESSION_CACHE = -8,
    XPP_GL_SESSION_COPY = -9
};
typedef int (*xpp_gl_session_callback)(void *context);
/* Backing dimensions must be powers of two, 8..2048. Allocation can fail. */
int xpp_gl_session_create(struct xpp_gl_session *, unsigned int width, unsigned int height);
/* Bind the private target, invoke callback, finish and restore the caller.
 * Propagate callback errors after restoration. Nested use is refused. */
int xpp_gl_session_run(struct xpp_gl_session *, xpp_gl_session_callback, void *context);
/* Read the validated X-T20 2.11 1024x512 or 1024x256 RGBA8 texture backing. Call only
 * from that session's run callback, after gles_finish(). The output is zeroed
 * and an error returned unless the bound FBO still owns the session texture. */
int xpp_gl_session_color_backing(struct xpp_gl_session *, struct xpp_gl_backing *);
/* Make the GPU-written texture buffer visible to CPU loads before the copy: nothing on the X-T20
 * (uncached DMP pool). Defined by the X-T20 backing only. */
void xpp_gl_session_texture_coherency(const void *texture, unsigned int bytes);
/* Copy a bounded source rectangle to top-down straight RGBA. The X-T20 2.11
 * adapter detiles layout 0xb and unpremultiplies the renderer's color bytes.
 * dst_stride is measured in bytes and may include padding. */
int xpp_gl_backing_copy_rgba(const struct xpp_gl_backing *, unsigned int x,
    unsigned int y, unsigned int width, unsigned int height,
    unsigned char *dst, unsigned int dst_stride);
/* The same rectangle as fully opaque words in the X-Processor 4 stock pixel order (memory bytes
 * A,B,G,R): the bytes xpp_gl_backing_copy_rgba followed by an opaque stock-order convert would
 * give, in one pass. x and width must be multiples of 4; dst is word aligned, its stride in words. */
int xpp_gl_backing_copy_stock_opaque(const struct xpp_gl_backing *, unsigned int x,
    unsigned int y, unsigned int width, unsigned int height,
    unsigned int *dst, unsigned int dst_stride_words);
/* Export [top, bottom) in the visible view using the stock DMP copy engine.
 * Both bounds and view_height are in scanlines aligned to eight rows. The
 * destination is a leased, DMA-addressable buffer at the backing's row pitch.
 * Call within the current session after gles_finish() under VGLIB's EGL lock.
 * Stock copy completion precedes return. This does not publish the buffer. */
int FM_xpp_export_band(const struct xpp_gl_session *, const struct xpp_gl_backing *,
    unsigned int destination, unsigned int destination_bytes,
    unsigned int view_height, unsigned int top, unsigned int bottom);
/* Resolve a freshly drawn top-down rectangle in place, keeping ABGR tiles. */
void FM_xpp_resolve_alpha(const struct xpp_gl_backing *, unsigned int view_height,
    unsigned int left, unsigned int top, unsigned int right, unsigned int bottom);
/* Idempotent. Failed cleanup retains owned handles for retry; never memset a
 * live session. A failed binding restoration retains its recovery binding. */
int xpp_gl_session_destroy(struct xpp_gl_session *);
#endif
