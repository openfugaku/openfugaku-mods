#include "xpp_gl_session.h"
#include "xpp_gles.h"
#include <stdint.h>
#include <string.h>

extern void *egl_get_proc_address(const char *name);
extern void *xpp_gl_current_context(void);
extern void *xpp_gl_texture_lookup(void *name_space, unsigned int name);

typedef unsigned int (*FM_EglCurrentContext)(void);

/* Diagnostic: last refused check (line) and the word it compared. */
volatile unsigned int xpp_gl_session_backing_refusal[2];
#define XPP_BACKING_REFUSE(value) do { \
        xpp_gl_session_backing_refusal[0] = __LINE__; \
        xpp_gl_session_backing_refusal[1] = (unsigned int)(value); \
        return XPP_GL_SESSION_BACKING; } while (0)

int xpp_gl_session_color_backing(struct xpp_gl_session *s, struct xpp_gl_backing *out)
{
    FM_EglCurrentContext current_context;
    void *stock_context;
    volatile unsigned int *context, *entry, *texture, *record, *framebuffer;
    unsigned int name_space, bound_framebuffer = 0, error;
    struct xpp_gl_backing backing = {0};
    if (!out) return XPP_GL_SESSION_STATE;
    memset(out, 0, sizeof *out);
    if (!s || !s->active || !s->context || !s->framebuffer || !s->texture ||
        !FM_gles_ready()) return XPP_GL_SESSION_STATE;
    if (s->width != 1024u || (s->height != 512u && s->height != 256u))
        return XPP_GL_SESSION_BACKING;
    current_context = (FM_EglCurrentContext)egl_get_proc_address("eglGetCurrentContext");
    if (!current_context) return XPP_GL_SESSION_EXPORT;
    if (current_context() != s->context) return XPP_GL_SESSION_STATE;

    /* The GL singleton's +0x18 is the state used by stock entrypoints.
     * Resolve the session texture by its name, independent of the active unit. */
    stock_context = xpp_gl_current_context();
    if (!stock_context) XPP_BACKING_REFUSE(0);
    context = (volatile unsigned int *)((unsigned char *)stock_context + 0x18u);
    context = (volatile unsigned int *)(uintptr_t)*context;
    if (!context) XPP_BACKING_REFUSE(0);
    name_space = context[0x12a8u / 4u];
    if (!name_space) XPP_BACKING_REFUSE(0);
    entry = (volatile unsigned int *)xpp_gl_texture_lookup((void *)(uintptr_t)name_space,
                                                           s->texture);
    if (!entry || entry[0] != s->texture || !entry[1]) XPP_BACKING_REFUSE(entry ? entry[0] : 0);
    texture = (volatile unsigned int *)(uintptr_t)entry[1];

    /* Require the active FBO and its stock attachment descriptor to own the
     * session texture before exposing the allocation. */
    gles_get_integer(0x8ca6u, (int *)&bound_framebuffer); /* GL_FRAMEBUFFER_BINDING_OES */
    /* This is usually the first error read after the frame's drawing, so a
     * draw-time error (out of memory) surfaces here: keep its code. */
    error = gles_get_current_error();
    if (error) { s->gl_error = error; return XPP_GL_SESSION_GL; }
    if (bound_framebuffer != s->framebuffer || !context[0x124cu / 4u] ||
        !context[0x1250u / 4u]) XPP_BACKING_REFUSE(bound_framebuffer);
    framebuffer = (volatile unsigned int *)(uintptr_t)context[0x1248u / 4u];
    if (!framebuffer) XPP_BACKING_REFUSE(0);
    /* 0x1702 (GL_TEXTURE) selects the texture-object path in the stock
     * framebuffer update; 0x8d41 is a renderbuffer. */
    if (framebuffer[1] != 0x1702u) XPP_BACKING_REFUSE(framebuffer[1]);
    if (framebuffer[2] != (unsigned int)(uintptr_t)texture) XPP_BACKING_REFUSE(framebuffer[2]);
    if (framebuffer[8] != 0xbu) XPP_BACKING_REFUSE(framebuffer[8]);

    /* Check requested and allocated RGBA8 dimensions, tiled mode, and the
     * complete allocation record with its 4096-byte row stride. */
    if (texture[0] != 1024u) XPP_BACKING_REFUSE(texture[0]);
    if (texture[1] != s->height) XPP_BACKING_REFUSE(texture[1]);
    if (texture[2] != 0x1908u) XPP_BACKING_REFUSE(texture[2]);
    if (texture[3] != 0x1401u) XPP_BACKING_REFUSE(texture[3]);
    if (texture[0x1cu / 4u] != 1024u) XPP_BACKING_REFUSE(texture[0x1cu / 4u]);
    if (texture[0x20u / 4u] != s->height) XPP_BACKING_REFUSE(texture[0x20u / 4u]);
    /* The tiled layout is the attachment descriptor's tag 0xb checked above
     * (+0xc0 == 0x3fdf in 0xd9784c belongs to EGL surfaces, not textures). */
    record = (volatile unsigned int *)(uintptr_t)texture[0x1ccu / 4u];
    if (!record || !texture[0x1c4u / 4u] || !texture[0x1c8u / 4u])
        XPP_BACKING_REFUSE(record);
    if (record[1] != texture[0x1c4u / 4u]) XPP_BACKING_REFUSE(record[1]);
    if (record[2] != texture[0x1c8u / 4u]) XPP_BACKING_REFUSE(record[2]);
    if (record[3] != 1024u * s->height * 4u) XPP_BACKING_REFUSE(record[3]);
    if (record[4] != 1024u * 4u) XPP_BACKING_REFUSE(record[4]);
    if (record[5] != 0x8102u) XPP_BACKING_REFUSE(record[5]);

    /* Cache maintenance is the target's: the X-T20 maps the DMP pool uncached (stock's own tiled
     * readback reads it with plain loads), the X-T3 cached. Never the stock whole-cache routine:
     * it migrates the calling thread across both cores, and calling it from the UI task hung
     * VGLIB's concurrent call in the emulator. */
    if (current_context() != s->context) return XPP_GL_SESSION_STATE;
    backing.cpu = (unsigned char *)(uintptr_t)texture[0x1c4u / 4u];
    backing.dmp = texture[0x1c8u / 4u];
    backing.width = 1024u;
    backing.height = s->height;
    backing.bpp = 4u;
    backing.layout = 0xbu;
    xpp_gl_session_texture_coherency(backing.cpu, 1024u * s->height * 4u);
    *out = backing;
    return 0;
}
