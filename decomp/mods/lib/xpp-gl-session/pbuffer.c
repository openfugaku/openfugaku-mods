#include "xpp_gl_session.h"
#include "xpp_gles.h"
#include "x70_gles.h"
#include <string.h>
extern void *egl_get_proc_address(const char *name);

struct FM_EglApi {
    unsigned int (*display)(unsigned int);
    unsigned int (*initialize)(unsigned int, unsigned int *, unsigned int *);
    unsigned int (*api)(void), (*bind)(unsigned int);
    unsigned int (*choose)(unsigned int, const unsigned int *, unsigned int *, unsigned int, unsigned int *);
    unsigned int (*create)(unsigned int, unsigned int, unsigned int, const unsigned int *);
    unsigned int (*destroy)(unsigned int, unsigned int);
    unsigned int (*surface)(unsigned int, unsigned int, const unsigned int *);
    unsigned int (*destroy_surface)(unsigned int, unsigned int);
    unsigned int (*current)(unsigned int, unsigned int, unsigned int, unsigned int);
    unsigned int (*context)(void), (*current_display)(void), (*current_surface)(unsigned int);
    unsigned int (*error)(void);
};
static struct FM_EglApi FM_egl;
static unsigned int FM_ready;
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
    FM_LOAD(destroy, "eglDestroyContext"); FM_LOAD(surface, "eglCreatePbufferSurface");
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
static int FM_restore(struct xpp_gl_session *s)
{
    const struct xpp_gl_binding *b = &s->owner;
    if (!s->restore_pending) return 0;
    if (s->context && FM_egl.context() == s->context &&
        !FM_egl.current(s->display, 0, 0, 0)) goto error;
    if (!FM_egl.bind(b->api)) goto error;
    if (b->context && !FM_egl.current(b->display, b->draw, b->read, b->context)) goto error;
    if (FM_egl.api() != b->api || FM_egl.context() != b->context ||
        FM_egl.current_display() != b->display || FM_egl.current_surface(0x3059) != b->draw ||
        FM_egl.current_surface(0x305a) != b->read) goto error;
    s->restore_pending = 0;
    return 0;
error:
    s->egl_error = FM_egl.error();
    return XPP_GL_SESSION_EGL;
}
static int FM_current(struct xpp_gl_session *s, xpp_gl_session_callback callback, void *context)
{
    int result = 0;
    if (!s || s->active || !s->context || !s->surface || !callback) return XPP_GL_SESSION_STATE;
    if (FM_restore(s)) return XPP_GL_SESSION_EGL;
    FM_save(s); s->active = 1;
    if (!FM_egl.bind(0x30a0) || !FM_egl.current(s->display, s->surface, s->surface, s->context)) {
        s->egl_error = FM_egl.error(); result = XPP_GL_SESSION_EGL;
    } else {
        gles_bind_framebuffer(0x8d40, s->framebuffer);
        result = callback(context);
        if (FM_egl.context() != s->context) result = XPP_GL_SESSION_STATE;
        else {
            gles_finish();
            unsigned int error = gles_get_current_error();
            if (error) { s->gl_error = error; result = XPP_GL_SESSION_GL; }
        }
    }
    if (FM_restore(s)) result = XPP_GL_SESSION_EGL;
    s->active = 0;
    return result;
}
int xpp_gl_session_run(struct xpp_gl_session *s, xpp_gl_session_callback callback, void *context)
{
    if (!s || !s->framebuffer) return XPP_GL_SESSION_STATE;
    return FM_current(s, callback, context);
}
static int FM_delete(void *context)
{
    struct xpp_gl_session *s = context;
    gles_bind_framebuffer(0x8d40, 0);
    if (s->framebuffer) gles_delete_framebuffers(1, &s->framebuffer);
    if (s->texture) gles_delete_textures(1, &s->texture);
    unsigned int error = gles_get_current_error();
    if (error) { s->gl_error = error; return XPP_GL_SESSION_GL; }
    s->framebuffer = s->texture = 0;
    return 0;
}
/* Release what a failed create made, without restoring the caller's binding
 * first: FM_restore can fail after unbinding this session, and destroying
 * through xpp_gl_session_destroy would then leak the context, surface and
 * texture. The texture names live in this context, so they are deleted
 * while it is current (re-made current if an earlier restore attempt
 * unbound it); the binding is then released, and only then are context and
 * surface destroyed, in xpp_gl_session_destroy's order. A failed unbind
 * keeps the context and surface: a current context is never destroyed. */
static void FM_release_created(struct xpp_gl_session *s)
{
    if ((s->texture || s->framebuffer) && s->context &&
        FM_egl.context() != s->context &&
        !(s->surface && FM_egl.bind(0x30a0) &&
          FM_egl.current(s->display, s->surface, s->surface, s->context)))
        s->egl_error = FM_egl.error();
    if ((s->texture || s->framebuffer) && s->context &&
        FM_egl.context() == s->context) {
        (void)FM_delete(s);
        /* FM_delete zeroes the names only when no GL error followed the
         * deletes; the context destroy below releases them either way. */
        s->framebuffer = s->texture = 0;
    }
    if (s->context && FM_egl.context() == s->context &&
        !FM_egl.current(s->display, 0, 0, 0)) {
        s->egl_error = FM_egl.error();
        return;
    }
    if (s->context) {
        if (FM_egl.destroy(s->display, s->context)) s->context = 0;
        else s->egl_error = FM_egl.error();
    }
    if (s->surface) {
        if (FM_egl.destroy_surface(s->display, s->surface)) s->surface = 0;
        else s->egl_error = FM_egl.error();
    }
    if (!s->context && !s->surface) s->display = s->configuration = 0;
}
int xpp_gl_session_destroy(struct xpp_gl_session *s)
{
    int result;
    if (!s || s->active) return XPP_GL_SESSION_STATE;
    if (FM_restore(s)) return XPP_GL_SESSION_EGL;
    if (s->texture || s->framebuffer) {
        /* The context's own destruction frees what a GL error left here. */
        result = FM_current(s, FM_delete, s);
        if (result && result != XPP_GL_SESSION_GL) return result;
    }
    if (s->context) {
        if (!FM_egl.destroy(s->display, s->context)) goto error;
        s->context = 0;
    }
    if (s->surface) {
        if (!FM_egl.destroy_surface(s->display, s->surface)) goto error;
        s->surface = 0;
    }
    s->display = s->configuration = 0;
    return 0;
error:
    s->egl_error = FM_egl.error();
    return XPP_GL_SESSION_EGL;
}
int xpp_gl_session_create(struct xpp_gl_session *s, unsigned int width, unsigned int height)
{
    int result;
    const unsigned int attributes[] = {0x3033, 3, 0x3040, 1, 0x3024, 8, 0x3023, 8,
        0x3022, 8, 0x3021, 0, 0x3025, 0, 0x3026, 0, 0x3038};
    const unsigned int context_attributes[] = {0x3098, 1, 0x3ffc, 1, 0x3ffd, 0x50000, 0x3ffe, 0x20000, 0x3038};
    const unsigned int surface_attributes[] = {0x3057, width, 0x3056, height, 0x3038};
    if (!s || s->active || s->restore_pending || s->context || s->surface || s->texture || s->framebuffer)
        return XPP_GL_SESSION_STATE;
    if (width < 8 || height < 8 || width > 2048 || height > 2048 ||
        (width & (width - 1)) || (height & (height - 1))) return XPP_GL_SESSION_SIZE;
    result = FM_load(); if (result) return result;
    memset(s, 0, sizeof *s); s->width = width; s->height = height;
    FM_save(s); s->active = 1;
    s->display = FM_egl.display(0);
    if (!s->display || !FM_egl.initialize(s->display, &s->major, &s->minor) || !FM_egl.bind(0x30a0) ||
        !FM_egl.choose(s->display, attributes, &s->configuration, 1, &s->configuration_count) || !s->configuration_count || !s->configuration) goto error;
    s->context = FM_egl.create(s->display, s->configuration, 0, context_attributes);
    if (!s->context) goto error;
    s->surface = FM_egl.surface(s->display, s->configuration, surface_attributes);
    if (!s->surface || !FM_egl.current(s->display, s->surface, s->surface, s->context)) goto error;
    /* The native pbuffer borrows a display target. Only the private texture
     * and FBO are used for drawing, through the checked GLES texture pool. */
    gles_gen_textures(1, &s->texture); gles_bind_texture(0x0de1, s->texture);
    gles_tex_image2d(0x0de1, 0, 0x1908, width, height, 0, 0x1908, 0x1401, 0);
    gles_gen_framebuffers(1, &s->framebuffer); gles_bind_framebuffer(0x8d40, s->framebuffer);
    gles_framebuffer_texture2d(0x8d40, 0x8ce0, 0x0de1, s->texture, 0);
    s->framebuffer_status = gles_check_framebuffer_status(0x8d40);
    s->gl_error = gles_get_current_error();
    if (!s->texture || !s->framebuffer || s->gl_error) result = XPP_GL_SESSION_GL;
    else if (s->framebuffer_status != 0x8cd5) result = XPP_GL_SESSION_FRAMEBUFFER;
    goto finish;
error:
    s->egl_error = FM_egl.error(); result = XPP_GL_SESSION_EGL;
finish:
    if (!result && FM_restore(s)) result = XPP_GL_SESSION_EGL;
    s->active = 0;
    if (!result) return 0;
    /* A failed create (or its failed restore) releases everything create
     * made whether or not restoring the caller succeeds; the restore
     * attempt after the release reports its failure as the create error. */
    FM_release_created(s);
    if (FM_restore(s)) result = XPP_GL_SESSION_EGL;
    return result;
}
