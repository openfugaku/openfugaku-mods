#include "x70mod.h"
#include "api.h"
#include "fm_gl.h"
#include "fm_gpu_calibration.h"
#include "fm_gl_display.h"
#include "fm_allocators.h"
#include "straight_alpha.h"
#include "x70_egl.h"
#include "x70_gles.h"
#include "x70_compositor.h"
#include "x70_lifetime.h"
#include "x70_menu.h"
#include "x70_timer_clock.h"
#include "fm_work.h"
#include "fm_task_stack.h"
#include "fm_caches.h"
#include "graphics/openvg/vglib/render_state.h"
#include "graphics/backend/graphics_native_extra.h"
#include "graphics/openvg/core/vgc_commands.h"
#include "graphics/gles/egl_current_binding.h"
#include "graphics/gles/gles_resource.h"
#ifndef GL_DISPLAY_UNCACHED_ALIAS
#include "gen/gl_display_target.generated.h"
#endif
/* release_uncached tells graphics-heap blocks by the alias bit. */
_Static_assert(GL_DISPLAY_UNCACHED_ALIAS != 0, "gl-display needs a target with an uncached DRAM alias");
#include <string.h>

extern unsigned int graphics_allocate_locked(unsigned int bytes, unsigned int alignment);
extern void graphics_release_heap_address(unsigned int address);
struct egl_binding_thread;
extern unsigned int egl_prepare_current_api(struct egl_binding_thread *, unsigned int);
extern int graphics_submit_render_buffer_checked_adapter(unsigned int,
    const unsigned int *, unsigned int, struct vgc_command_context *);
extern struct egl_runtime *egl_get_runtime(void);
extern struct egl_binding_display *egl_find_native_display(struct egl_runtime *, unsigned int);
extern int egl_registry_contains(struct egl_registry *, void *);
extern int vglib_api_get_mode(void);

#define GL_RENDER_STACK_SIZE 0x6000u
#define GL_RENDER_STACK_GUARD_SIZE 16u
#define GL_RENDER_STACK_GUARD_BYTE 0xa5u
#define GL_RENDER_STACK_SENTINEL_BYTE 0x5au

/* Read before the member names below become macros. */
X70_SHARED unsigned int FM_GLDisplay_memberOffsets[FM_GL_DISPLAY_MEMBER_COUNT]
__attribute__((used)) = {
    __builtin_offsetof(struct FM_GLDisplay, stats),
    __builtin_offsetof(struct FM_GLDisplay, session_state),
    __builtin_offsetof(struct FM_GLDisplay, targets),
    __builtin_offsetof(struct FM_GLDisplay, flip),
    __builtin_offsetof(struct FM_GLDisplay, extra_buffer_allocation),
    __builtin_offsetof(struct FM_GLDisplay, render_stack),
    __builtin_offsetof(struct FM_GLDisplay, schedule.requested),
    __builtin_offsetof(struct FM_GLDisplay, render_queued),
};

/* Keeps the read-only table in the image for host tests. */
X70_TOOL_ENTRY(FM_GLDisplay_memberOffsets);
__attribute__((used)) unsigned int FM_GLDisplay_memberOffset(unsigned int member)
{
    return member < FM_GL_DISPLAY_MEMBER_COUNT ? FM_GLDisplay_memberOffsets[member] : 0;
}

/* SET-UP render high-water is checked for 50% headroom by focalized_ui_test_support.py. */
static struct FM_GLDisplay *current;
static struct FM_GLDisplay *presenting;
static struct FM_GLDisplay *poll_display;
/* The stock placement: the pixel band comes from the graphics heap and the
 * retained frame too. */
static void release_uncached(void *pointer)
{
    unsigned int address = (unsigned int)pointer;
    if (address) graphics_release_heap_address(address & ~GL_DISPLAY_UNCACHED_ALIAS);
}

int FM_GLDisplayStorage_reserveStock(struct FM_GLDisplayStorage *storage,
                                     unsigned int width, unsigned int height,
                                     unsigned int retained)
{
    unsigned int allocation;
    if (!storage || !width || !height) return FM_GL_ERROR_INVALID_VIEW;
    *storage = (struct FM_GLDisplayStorage){0};
    allocation = graphics_allocate_locked(width * 16u * 4u, ~127u);
    if (allocation) {
        storage->pixel_band = (unsigned char *)(allocation | GL_DISPLAY_UNCACHED_ALIAS);
        storage->pixel_band_bytes = width * 16u * 4u;
    }
    if (retained) {
        void *frame = 0;
        allocation = graphics_allocate_locked(width * height * 4u, ~4095u);
        if (allocation) frame = (void *)(allocation | GL_DISPLAY_UNCACHED_ALIAS);
        storage->retained = frame;
        storage->retained_bytes = frame ? width * height * 4u : 0;
        if (!frame) {
            release_uncached(storage->pixel_band);
            *storage = (struct FM_GLDisplayStorage){0};
            return FM_GL_ERROR_EXTRA_BUFFER_ALLOC;
        }
    }
    if (!storage->pixel_band) {
        FM_GLDisplayStorage_releaseStock(storage);
        return FM_GL_ERROR_PIXEL_BAND_ALLOC;
    }
    return 0;
}

void FM_GLDisplayStorage_releaseStock(struct FM_GLDisplayStorage *storage)
{
    if (!storage) return;
    release_uncached(storage->retained);
    release_uncached(storage->pixel_band);
    *storage = (struct FM_GLDisplayStorage){0};
}

/* Named before the member macros below, so the storage's own members can be
 * read here. */
static void take_storage(struct FM_GLDisplay *display,
                         const struct FM_GLDisplayStorage *storage)
{
    if (!storage) return;
    display->storage_retained = storage->retained;
    display->storage_retained_bytes = storage->retained_bytes;
    display->storage_pixel_band = storage->pixel_band;
    display->storage_pixel_band_bytes = storage->pixel_band_bytes;
    display->storage_render_stack = storage->render_stack;
    display->storage_render_stack_bytes = storage->render_stack_bytes;
}

#define render_stack (current->render_stack)
#define gl (current->session)
#define stats (current->stats)
#define session_state (current->session_state)
#define continuous (current->continuous)
#define uncapped (current->uncapped)
#define requested (current->schedule.requested)
#define render_queued (current->render_queued)
#define failed (current->failed)
#define released (current->released)
#define rendering (current->schedule.rendering)
#define gl_visible (current->gl_visible)
#define initializing (current->initializing)
#define targets (current->targets)
#define shown_pixels (current->shown_pixels)
#define extra_buffer (current->extra_buffer)
#define extra_buffer_allocation (current->extra_buffer_allocation)
#define pixel_band (current->pixel_band)
#define pixel_band_allocation (current->pixel_band_allocation)
#define tiled_targets (current->tiled_targets)
#define active_damage (current->active_damage)
#define completed_damage (current->completed_damage)
#define output_ms (current->output_ms)
#define output_period_ms (current->output_period_ms)
#define output_updating (current->output_updating)
#define presentation_pending (current->presentation_pending)
#define empty_presentation (current->empty_presentation)
#define copy_target_plus1 (current->copy_target_plus1)
#define resize_wanted (current->resize_wanted)
#define backing_drawn (current->backing_drawn)
#define present_retained (current->present_retained)

typedef char thread_view_mapping_offset[
    __builtin_offsetof(struct thread_view, command_mapping) == 0x40 ? 1 : -1];

/* ES color storage uses bottom-up 8x8 Morton tiles; the display fetches
 * top-down linear rows.
 * Two tile bands make the conversion in place without another full frame. */
struct pixel_run { unsigned int pixels[8]; } __attribute__((__may_alias__));
typedef unsigned long long pixel_pair __attribute__((__may_alias__));
static void copy_pixels(unsigned int *__restrict destination,
    const unsigned int *__restrict source, unsigned int count)
{
    /* Whole aligned runs let ARM use block transfers for the scratch copy. */
    for (; count; count -= 8, destination += 8, source += 8)
        *(struct pixel_run *)destination = *(const struct pixel_run *)source;
}
static void convert_band(unsigned int *__restrict destination,
    const unsigned int *__restrict source, unsigned int width, unsigned int tiled)
{
    static const unsigned char morton_y[8] = {0, 2, 8, 10, 32, 34, 40, 42};
    unsigned int remaining, row;
    /* Walk a linear row at a time so tile-row offsets and strides stay out
     * of the pixel loop. Each transfer covers two aligned adjacent pixels. */
    if (tiled) for (row = 0; row < 8; ++row) {
        const pixel_pair *linear = (const void *)(source + (7 - row) * width);
        pixel_pair *tile = (void *)(destination + morton_y[row]);
        for (remaining = width; remaining; remaining -= 8, linear += 4, tile += 32) {
            tile[0] = linear[0]; tile[2] = linear[1];
            tile[8] = linear[2]; tile[10] = linear[3];
        }
    } else for (row = 0; row < 8; ++row) {
        pixel_pair *linear = (void *)(destination + (7 - row) * width);
        const pixel_pair *tile = (const void *)(source + morton_y[row]);
        for (remaining = width; remaining; remaining -= 8, linear += 4, tile += 32) {
            linear[0] = tile[0]; linear[1] = tile[2];
            linear[2] = tile[8]; linear[3] = tile[10];
        }
    }
}
static void export_row_pair(unsigned int *top, unsigned int *bottom,
    const unsigned int *source, unsigned int count)
{
#if defined(__arm__)
    /* Each Morton block stores two rows interleaved in pairs. Load both
     * rows together and scatter the registers directly to linear rows. */
    __asm__ volatile(
        "1:\n\t"
        "ldmia %[source]!, {r0-r7}\n\t"
        "stmia %[bottom]!, {r0, r1, r4, r5}\n\t"
        "stmia %[top]!, {r2, r3, r6, r7}\n\t"
        "add %[source], %[source], #32\n\t"
        "ldmia %[source]!, {r0-r7}\n\t"
        "stmia %[bottom]!, {r0, r1, r4, r5}\n\t"
        "stmia %[top]!, {r2, r3, r6, r7}\n\t"
        "add %[source], %[source], #160\n\t"
        "subs %[count], %[count], #8\n\t"
        "bne 1b"
        : [top] "+r" (top), [bottom] "+r" (bottom),
          [source] "+r" (source), [count] "+r" (count)
        : : "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "cc", "memory");
#else
    for (; count; count -= 8, top += 8, bottom += 8, source += 64) {
        unsigned int i;
        for (i = 0; i < 8; ++i) {
            unsigned int x = (i & 1u) | (i & 2u) << 1 | (i & 4u) << 2;
            top[i] = source[x + 2];
            bottom[i] = source[x];
        }
    }
#endif
}

static void export_rectangle(unsigned int *destination,
    const unsigned int *source, const struct FM_Rect *damage)
{
    static const unsigned char morton_y[8] = {0, 2, 8, 10, 32, 34, 40, 42};
    unsigned int y, x, width = stats.width;
    unsigned int left = (unsigned int)damage->left & ~7u;
    unsigned int right = ((unsigned int)damage->right + 7u) & ~7u;
    if (right <= left) return;
    for (y = damage->top; y < (unsigned int)damage->bottom;) {
        unsigned int row = stats.height - 1 - y;
        if ((row & 1u) && y + 1 < (unsigned int)damage->bottom) {
            const unsigned int *pair = source + ((row - 1) & ~7u) * width +
                left * 8 + morton_y[(row - 1) & 7u];
            export_row_pair(destination + y * width + left,
                destination + (y + 1) * width + left, pair, right - left);
            y += 2;
            continue;
        }
        const pixel_pair *tile = (const void *)(source + (row & ~7u) * width +
            left * 8 + morton_y[row & 7u]);
        pixel_pair *linear = (void *)(destination + y * width + left);
        for (x = left; x < right; x += 8, linear += 4, tile += 32) {
            linear[0] = tile[0]; linear[1] = tile[2];
            linear[2] = tile[8]; linear[3] = tile[10];
        }
        ++y;
    }
}

static void straighten_pixels(unsigned int *pixels, unsigned int count)
{
    unsigned int i;
    for (i = 0; i < count; ++i) {
        unsigned int pixel = pixels[i];
        if ((pixel & 255u) != 255u && (pixel & 0xffffff00u))
            pixels[i] = FM_GL_straightAlpha(pixel);
    }
}

static void export_pixels(unsigned int *destination,
    const unsigned int *source, const struct FM_GLDamage *damage)
{
    unsigned int i;
    const unsigned int bytes = stats.width * stats.height * 4u;
    /* Drawing has finished and the linear target is exclusively ours until
     * publication. Retire stale CPU aliases before consuming GPU storage;
     * publish the CPU's writes before the display reads the destination. */
    unsigned int *cached_destination = FM_Caches_claim(destination, bytes, FM_CACHES_NONE);
    const unsigned int *cached_source = FM_Caches_claim((void *)source, bytes, FM_CACHES_NONE);
    /* A target off whole lines is refused a claim (lib/caches): export through the given alias instead. */
    if (cached_destination)
        destination = cached_destination;
    if (cached_source)
        source = cached_source;
    if (!damage->count) {
        const struct FM_Rect rectangle = {damage->left, damage->top,
            damage->right, damage->bottom};
        export_rectangle(destination, source, &rectangle);
    } else for (i = 0; i < damage->count; ++i)
        export_rectangle(destination, source, &damage->rectangles[i]);
    /* Neither cached alias outlives this copy: stock and the GPU regain
     * uncached ownership, and either allocation may later be released.
     * Only these two buffers are maintained, by line. */
    FM_Caches_transfer(destination, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_Caches_transfer(source, bytes, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}
static void target_layout(unsigned int target, unsigned int tiled)
{
    unsigned int y, width = stats.width, height = stats.height;
    unsigned int *pixels = targets[target], *band = (void *)pixel_band;
    if (tiled_targets[target] == tiled) return;
    /* Preserve opposite tile bands before writing either one. Folding the
     * vertical flip into conversion avoids a second full-frame row swap. */
    for (y = 0; y < (height + 1) / 2; y += 8) {
        unsigned int *top = pixels + y * width;
        unsigned int *bottom = pixels + (height - y - 8) * width;
        copy_pixels(band, top, width * 8);
        if (top != bottom) {
            copy_pixels(band + width * 8, bottom, width * 8);
            convert_band(top, band + width * 8, width, tiled);
        }
        convert_band(bottom, band, width, tiled);
    }
    tiled_targets[target] = tiled;
}

/* Repainted damage starts clear (or is covered by opaque draws). Resolve
 * only those pixels after rendering, leaving unchanged straight pixels alone. */
static inline __attribute__((always_inline)) void resolve_pixel(unsigned int *pixel)
{
    unsigned int value = *pixel;
    if ((value & 255u) != 255u && (value & 0xffffff00u))
        *pixel = FM_GL_straightAlpha(value);
}

/* Translucent frames are mostly runs of one color: convert each run once. */
static void resolve_words(unsigned int *pixel, unsigned int count)
{
    unsigned int *end = pixel + count, in = 0, out = 0;
    for (; pixel < end; ++pixel) {
        unsigned int value = *pixel;
        if (value != in) {
            in = out = value;
            if ((value & 255u) != 255u && (value & 0xffffff00u))
                out = FM_GL_straightAlpha(value);
        }
        if (out != value) *pixel = out;
    }
}

static void resolve_rectangle(unsigned int *source, const struct FM_Rect *r)
{
    static const unsigned char morton_x[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    static const unsigned char morton_y[8] = {0, 2, 8, 10, 32, 34, 40, 42};
    int x, y;
    /* Complete 8 x 8 tiles are contiguous within a band. Even a partial
     * rectangle can use the run converter on its interior. Its edges must
     * stay exact: pixels outside the damage are already straight alpha. */
    const int left = (r->left + 7) & ~7;
    const int right = r->right & ~7;
    const int top = (r->top + 7) & ~7;
    const int bottom = r->bottom & ~7;
    const int bands = !(stats.height & 7) && left < right && top < bottom;
    if (bands) {
        for (y = top; y < bottom; y += 8)
            resolve_words(source + (stats.height - 8u - y) * stats.width + left * 8,
                          (unsigned int)(right - left) * 8u);
        if (left == r->left && right == r->right && top == r->top && bottom == r->bottom)
            return;
    }
    for (y = r->top; y < r->bottom; ++y) {
        unsigned int row = stats.height - 1u - y;
        unsigned int *base = source + (row & ~7u) * stats.width + morton_y[row & 7u];
        x = r->left;
        for (; (x & 7) && x < r->right; ++x)
            resolve_pixel(base + (x & ~7) * 8 + morton_x[x & 7]);
        if (bands && y >= top && y < bottom) x = right;
        for (; x + 8 <= r->right; x += 8) {
            unsigned int *tile = base + x * 8;
            resolve_pixel(tile);      resolve_pixel(tile + 1);
            resolve_pixel(tile + 4);  resolve_pixel(tile + 5);
            resolve_pixel(tile + 16); resolve_pixel(tile + 17);
            resolve_pixel(tile + 20); resolve_pixel(tile + 21);
        }
        for (; x < r->right; ++x)
            resolve_pixel(base + (x & ~7) * 8 + morton_x[x & 7]);
    }
}

/* The painted rectangles of the last draw, taken before finish_draw lets the
 * UI task build the next frame in the same storage. */
static struct FM_Rect painted[FM_GL_PAINTED_RECTS];
static unsigned int painted_count = FM_GL_PAINTED_RECTS + 1u;

/* The GPU has finished; its storage is ours until the export. Every pixel
 * of the damage is read and most are kept, so read whole lines through the
 * cached alias instead of one uncached word at a time. The span is the tile
 * bands the damage touches (storage is bottom-up); the clean+invalidate after
 * the pass returns it to the GPU with no line of ours left in this core. */
static void resolve_damage(void)
{
    struct FM_GLResolve resolve;
    unsigned int j, offset = 0, bytes = 0;
    unsigned int *source = targets[2];
    struct FM_Rect r = {active_damage.left, active_damage.top,
        active_damage.right, active_damage.bottom};
    if (active_damage.opaque) return;
    if (gl.scale_framebuffer) r = (struct FM_Rect){0, 0, stats.width, stats.height};
    if (r.right <= r.left || r.bottom <= r.top) return;
    if (!(stats.height & 7u)) {
        const unsigned int top = (unsigned int)r.top & ~7u;
        const unsigned int bottom = ((unsigned int)r.bottom + 7u) & ~7u;
        offset = (stats.height - bottom) * stats.width;
        bytes = (bottom - top) * stats.width * 4u;
        void *cached = FM_Caches_claim(source + offset, bytes, FM_CACHES_NONE);
        if (cached) source = (unsigned int *)cached - offset;
        else bytes = 0;
    }
    if (gl.scale_framebuffer) resolve_rectangle(source, &r);
    else {
        struct FM_Rect damage;
        /* A view that knows which damaged pixels can still be premultiplied
         * names them; every other damaged pixel is already straight. */
        for (FM_GLResolve_begin(&resolve, &active_damage);
             FM_GLResolve_next(&resolve, &damage);) {
            if (painted_count > FM_GL_PAINTED_RECTS) {
                resolve_rectangle(source, &damage);
                continue;
            }
            /* Both lists are disjoint, so no pixel is resolved twice. */
            for (j = 0; j < painted_count; ++j) {
                const struct FM_Rect part = FM_Rect_intersect(damage, painted[j]);
                if (!FM_Rect_empty(part)) resolve_rectangle(source, &part);
            }
        }
    }
    if (bytes) FM_Caches_transfer(source + offset, bytes,
                                  FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
}

/* Each linear target may be one or more backing revisions behind. Keep
 * their missing regions separately; exporting only this frame's damage would
 * leave every other frame stale. Hidden stock rendering invalidates both. */
#define missing_export (current->missing_export)
#define exporting_band (current->exporting_band)
#define exporting_target (current->exporting_target)
#define export_epoch (current->export_epoch)

static void invalidate_exports(void)
{
    ++export_epoch;
    missing_export[0] = missing_export[1] = (struct FM_GLDamage){
        .right = stats.width, .bottom = stats.height};
}

static void include_export_rectangle(struct FM_GLDamage *damage, struct FM_Rect r)
{
    struct FM_Rect bounds = {damage->left, damage->top, damage->right, damage->bottom};
    r.left &= ~7;
    r.right = (r.right + 7) & ~7;
    if (r.right > (int)stats.width) r.right = stats.width;
    if (FM_Rect_empty(r)) return;
    if (FM_Rect_empty(bounds)) {
        *damage = (struct FM_GLDamage){.left = r.left, .top = r.top,
            .right = r.right, .bottom = r.bottom, .count = 1, .rectangles = {r}};
        return;
    }
    bounds = FM_Rect_join(bounds, r);
    damage->left = bounds.left;
    damage->top = bounds.top;
    damage->right = bounds.right;
    damage->bottom = bounds.bottom;
    /* A zero count already represents the whole bounding rectangle. */
    if (damage->count)
        damage->count = FM_Rects_include(damage->rectangles, damage->count,
                                         FM_GL_DAMAGE_RECTS, r);
}

static void include_export_damage(void)
{
    unsigned int i, j;
    for (i = 0; i < 2; ++i) {
        if (!active_damage.count) {
            include_export_rectangle(&missing_export[i], (struct FM_Rect){
                active_damage.left, active_damage.top, active_damage.right, active_damage.bottom});
        } else for (j = 0; j < active_damage.count; ++j)
            include_export_rectangle(&missing_export[i], active_damage.rectangles[j]);
    }
}

/* Stock resource operation 3: gles_resource+0x30, populated by
 * gles_submit_resource_surface_copy (0x00bac6c4). Keep EGL's validation,
 * command ordering, waiter and completion callbacks; narrow our own copy to
 * whole Morton tile rows. Source storage is bottom-up; scanout is top-down. */
struct surface_copy_payload {
    unsigned int source, destination, extra, source_format, destination_format;
    unsigned int flags, width, height;
};
static void submit_export_band(void *callbacks, struct gles_resource_callbacks **slot)
{
    struct gles_resource *resource = (void *)((unsigned char *)callbacks - 4);
    struct surface_copy_payload *copy = (void *)resource->reserved_30;
    if (exporting_target && exporting_target <= 2 && resource->key == 3 &&
        copy->source == ((unsigned int)targets[2] & ~GL_DISPLAY_UNCACHED_ALIAS) &&
        (copy->destination & ~GL_DISPLAY_UNCACHED_ALIAS) == ((unsigned int)targets[exporting_target - 1u] & ~GL_DISPLAY_UNCACHED_ALIAS) &&
        !copy->extra && !copy->source_format && !copy->destination_format &&
        copy->flags == 1 && copy->width == stats.width && copy->height == stats.height &&
        !((stats.width | stats.height) & 7u) && exporting_band.bottom > exporting_band.top) {
        copy->source += (stats.height - exporting_band.bottom) * stats.width * 4u;
        copy->destination += exporting_band.top * stats.width * 4u;
        copy->height = exporting_band.bottom - exporting_band.top;
    }
#ifdef FM_GPU_CALIBRATION
    if (FM_GPU_active && exporting_target && resource->key == 3)
        FM_GPU_active->export_rows = copy->height;
#endif
    gles_signal_resource(callbacks, slot);
}
FM_HOOK_CALL(gles_submit_resource_surface_copy, gles_signal_resource, 2, submit_export_band);

static int export_target(unsigned int target)
{
    /* Export completed drawing as straight, linear scanout pixels. */
    if (gl.view.prepare_draw && extra_buffer) {
        unsigned int i, pixels = 0;
        if (target >= 2u) return FM_GL_ERROR_INVALID_RENDER_TARGET;
        if (gl.view.premultiplied_alpha && !active_damage.opaque) {
            gles_finish();
#ifdef X70MOD_DEBUG
            if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_DRAWN);
#endif
            resolve_damage();
#ifdef X70MOD_DEBUG
            if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_RESOLVED);
#endif
        }
        unsigned int epoch = export_epoch;
        include_export_damage();
        struct FM_GLDamage damage = missing_export[target];
        exporting_band = (struct export_band){(unsigned int)damage.top & ~7u,
            ((unsigned int)damage.bottom + 7u) & ~7u};
        if (exporting_band.bottom > stats.height) exporting_band.bottom = stats.height;
        if (damage.count) {
            for (i = 0; i < damage.count; ++i) {
                const struct FM_Rect *r = &damage.rectangles[i];
                pixels += (unsigned int)(r->right - r->left) * (unsigned int)(r->bottom - r->top);
            }
        } else pixels = (unsigned int)(damage.right - damage.left) *
            (unsigned int)(damage.bottom - damage.top);
        /* Keep CPU bursts bounded; the copy engine yields the CPU to input
         * and asset work during larger transfers. */
#ifdef FM_GPU_CALIBRATION
        const int force_gpu = FM_GPU_active != 0;
#else
        const int force_gpu = 0;
#endif
        if (!force_gpu && active_damage.opaque && pixels <= 128u * 1024u &&
            !((stats.width | stats.height) & 7u)) {
            /* Opaque drawing already has straight color bytes. The same
             * tile conversion used for resident presentation can copy the
             * missing regions after drawing finishes, without an EGL transfer. */
            gles_finish();
            export_pixels(targets[target], targets[2], &damage);
        } else {
            exporting_target = target + 1u;
            int copied = egl_copy_surface_to_pixmap(gl.display, gl.pixmap_surfaces[2], gl.pixmaps[target]);
            exporting_target = 0;
            if (!copied) return FM_GL_ERROR_EXPORT_PIXMAP;
        }
        if (epoch == export_epoch) missing_export[target] = (struct FM_GLDamage){0};
        return 0;
    }
    target_layout(target, 0);
    if (gl.view.premultiplied_alpha)
        straighten_pixels(targets[target], stats.width * stats.height);
    return 0;
}
#define layer (current->layer)
#define frame_completed_ms (current->frame_completed_ms)
#define draw_deferred (current->draw_deferred)
#define idle_pixmap_unbind (current->idle_pixmap_unbind)
/* Bits 0-1: shown buffer; bit 2: a finished frame waits; bits 3-4: its buffer. */
#define flip (current->flip)
#define open_poll_queued (current->open_poll_queued)
#define close_poll_queued (current->close_poll_queued)
#define SHOWN(f) ((f) & 3)
#define PENDING(f) ((f) & 4)
#define PENDING_INDEX(f) ((f) >> 3 & 3)

/* EGL can request a submission after the ES command ring has been released. */
static int submit_render_buffer(unsigned int channel, const unsigned int *buffer,
    void *surface_handle, struct vgc_command_context *commands)
{
    struct egl_binding_surface *surface = surface_handle;
    /* Vector atlas commands are finished before the pbuffer is released.
     * Re-submitting that detached command ring can block when the context is
     * rebound to a scanout target. */
    if (surface && surface->kind == 2u) return 1;
    if (!commands || !commands->cursor) return 0;
    return graphics_submit_render_buffer_checked_adapter(channel, buffer,
        (unsigned int)surface_handle, commands);
}

FM_HOOK_CALL(egl_prepare_current_api,
    graphics_submit_render_buffer_checked_adapter, 1, submit_render_buffer);

/* Stock's pixmap export queues resource opcode 7; its dispatcher at
 * 0x00bced18 refuses that opcode without retiring its callbacks. Our pixmaps
 * already use the displayed physical backing, so completion needs no export.
 * Drain real ES work at API switches. The frame path has already completed
 * its work (or skipped an empty update) before its final unbind. Leave stock
 * pixmaps and other callers on their original path. */
extern int graphics_wait_render_buffer_adapter(unsigned int, const void *,
    struct egl_binding_thread *, unsigned int);
static int finish_direct_pixmap(unsigned int channel, const void *display,
    struct egl_binding_thread *thread, unsigned int flags)
{
    unsigned int i;
    if (thread && (void *)thread->es_backend == gl.context) {
        for (i = 0; i < gl.surface_count; ++i)
            if ((void *)thread->draw[0] == gl.pixmap_surfaces[i]) {
                if (!idle_pixmap_unbind) gles_finish();
                return 1;
            }
    }
    return graphics_wait_render_buffer_adapter(channel, display, thread, flags);
}
FM_HOOK_CALL(egl_prepare_current_api, graphics_wait_render_buffer_adapter,
              1, finish_direct_pixmap);

static void render(void *context);
static void render_on_stack(void *context);
static void open_poll(void);
static void close_poll(void);

static void save_binding(struct FM_GLBinding *b)
{
    b->api = egl_query_api();
    b->display = egl_get_current_display_handle();
    b->context = (void *)egl_query_current_backend_value();
    b->draw = egl_get_current_surface_handle(EGL_DRAW);
    b->read = egl_get_current_surface_handle(EGL_READ);
}
static int restore_binding(const struct FM_GLBinding *b)
{
    FM_GLContext_unroute();
    if (!egl_bind_client_api((int)b->api)) return -1;
    if (b->display && !egl_make_current(b->display, b->draw, b->read, b->context)) return -1;
    return 0;
}

/* The display's three targets as native pixmaps, and the surfaces that draw
 * into them. */
static int create_surfaces(void)
{
    unsigned int index;
    for (index = 0; index < gl.surface_count; ++index) {
        /* Retained drawing binds only the tiled target. The two linear
         * scanout buffers are export destinations and need no EGL surfaces. */
        const struct graphics_native_record *stock =
            gl.stock_pixmaps[index < 2 ? index : 0];
        struct graphics_native_record *record;
        /* The ES color mapping uses this address directly; stock's shared
         * allocation base is not necessarily this pixmap's pixel address. */
        unsigned int allocation = (unsigned int)targets[index] & ~GL_DISPLAY_UNCACHED_ALIAS;
        record = graphics_native_create_record(0, stats.width, stats.height,
                                               stock->selector);
        if (!record) return FM_GL_ERROR_NATIVE_RECORD_ALLOC;
        record->reserved_08[0] = allocation;
        record->reserved_08[1] = 0;
        record->reserved_14[0] = record->reserved_14[1] = 0;
        record->value = (unsigned int)targets[index];
        gl.pixmaps[index] = record;
        if (gl.view.prepare_draw && extra_buffer && index < 2) continue;
        graphics_enable_allocation_override((void *)allocation);
        gl.pixmap_surfaces[index] = egl_create_pixmap_surface(
            gl.display, gl.configuration, record, 0);
        graphics_disable_allocation_override();
        if (!gl.pixmap_surfaces[index]) return FM_GL_ERROR_PIXMAP_SURFACE_ALLOC;
    }
    return 0;
}

static void destroy_records(void)
{
    unsigned int index;
    for (index = 0; index < 3; ++index) {
        if (gl.pixmaps[index]) graphics_native_destroy_record(0, gl.pixmaps[index]);
        gl.pixmaps[index] = 0;
    }
}

static int create_context(void)
{
    /* Render into the same native pixmaps that the compositor will present. */
    const int attributes[] = {
        EGL_SURFACE_TYPE, EGL_PIXMAP_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0,
        EGL_DEPTH_SIZE, (int)gl.view.depth_bits, EGL_STENCIL_SIZE, 0, EGL_NONE
    };
    const int context_attributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 1, 0x3ffc, 1,
        0x3ffd, 0x50000, 0x3ffe, 0x20000, EGL_NONE,
    };
    int count = 0, value = 0;
    if (gles_backend_initialize() != 1) return FM_GL_ERROR_GLES_BACKEND_INIT;
    if (!egl_choose_configurations(gl.display, attributes, &gl.configuration, 1, &count) ||
        count != 1) return FM_GL_ERROR_EGL_CONFIGURATION;
    if (egl_query_configuration(gl.display, gl.configuration, EGL_DEPTH_SIZE, &value)) stats.depth_bits = (unsigned int)value;
    if (egl_query_configuration(gl.display, gl.configuration, EGL_STENCIL_SIZE, &value)) stats.stencil_bits = (unsigned int)value;
    gl.context = egl_create_client_context(gl.display, gl.configuration, 0, context_attributes);
    if (!gl.context) return FM_GL_ERROR_CONTEXT_ALLOC;
    return 0;
}

static int create_scale_target(void)
{
    if (stats.render_width == stats.width && stats.render_height == stats.height)
        return 0;

    gles_gen_textures(1, &gl.scale_texture);
    if (!gl.scale_texture) return FM_GL_ERROR_SCALE_TEXTURE_ALLOC;
    gles_bind_texture(GL_TEXTURE_2D, gl.scale_texture);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gles_tex_parameter_integer_scalar(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gles_tex_image2d(GL_TEXTURE_2D, 0, GL_RGB,
                     (int)stats.render_width, (int)stats.render_height, 0,
                     GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 0);
    gles_gen_framebuffers(1, &gl.scale_framebuffer);
    if (!gl.scale_framebuffer) return FM_GL_ERROR_SCALE_FRAMEBUFFER_ALLOC;
    gles_bind_framebuffer(GL_FRAMEBUFFER, gl.scale_framebuffer);
    gles_framebuffer_texture2d(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, gl.scale_texture, 0);
    if (gles_check_framebuffer_status(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        gles_bind_framebuffer(GL_FRAMEBUFFER, 0);
        return FM_GL_ERROR_SCALE_FRAMEBUFFER_INCOMPLETE;
    }
    gles_bind_framebuffer(GL_FRAMEBUFFER, 0);
    return 0;
}

static void destroy_scale_target(void)
{
    if (gl.scale_framebuffer)
        gles_delete_framebuffers(1, &gl.scale_framebuffer);
    if (gl.scale_texture) gles_delete_textures(1, &gl.scale_texture);
    gl.scale_framebuffer = gl.scale_texture = 0;
}

static void present_scale_target(void)
{
    struct scale_vertex { short x, y, u, v; };
    const struct scale_vertex vertices[4] = {
        {0, 0, 0, (short)stats.render_height},
        {(short)stats.width, 0, (short)stats.render_width,
         (short)stats.render_height},
        {0, (short)stats.height, 0, 0},
        {(short)stats.width, (short)stats.height, (short)stats.render_width, 0},
    };

    gles_bind_framebuffer(GL_FRAMEBUFFER, 0);
    gles_viewport(0, 0, (int)stats.width, (int)stats.height);
    gles_disable(GL_SCISSOR_TEST);
    gles_disable(GL_BLEND);
    gles_disable(GL_DEPTH_TEST);
    gles_disable_client_state(GL_COLOR_ARRAY);
    gles_clear_color_float(0, 0, 0, 0);
    gles_clear(GL_COLOR_BUFFER_BIT);
    gles_matrix_mode(GL_PROJECTION);
    gles_load_identity();
    gles_ortho_float(0, (float)stats.width, (float)stats.height, 0, -1, 1);
    gles_matrix_mode(GL_MODELVIEW);
    gles_load_identity();
    gles_matrix_mode(GL_TEXTURE);
    gles_load_identity();
    gles_scale_float(1.0f / (float)stats.render_width,
                     1.0f / (float)stats.render_height, 1);
    gles_matrix_mode(GL_MODELVIEW);
    gles_active_texture(GL_TEXTURE0);
    gles_bind_texture(GL_TEXTURE_2D, gl.scale_texture);
    gles_enable(GL_TEXTURE_2D);
    gles_tex_env_integer_scalar(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    gles_vertex_pointer(2, GL_SHORT, sizeof vertices[0], &vertices[0].x);
    gles_tex_coord_pointer(2, GL_SHORT, sizeof vertices[0], &vertices[0].u);
    gles_enable_client_state(GL_VERTEX_ARRAY);
    gles_enable_client_state(GL_TEXTURE_COORD_ARRAY);
    gles_draw_arrays(GL_TRIANGLE_STRIP, 0, 4);
}

static int private_live(void)
{
    return gl.context || gl.pixmap_surfaces[0] || gl.pixmap_surfaces[1] ||
           gl.pixmap_surfaces[2] || gl.thread;
}

/* Make the private context current. The view creates its own GL objects after
 * this context has been bound. */
static int bind_private(unsigned int target)
{
    struct thread_view *thread = gles_device_get_backend_object();
    int result;
    if (target >= gl.surface_count || target >= 3) return FM_GL_ERROR_INVALID_RENDER_TARGET;
    if (!thread) return FM_GL_ERROR_NO_VGLIB_THREAD;
    if (gl.thread && gl.thread != thread) return FM_GL_ERROR_VGLIB_THREAD_MISMATCH;
    if (!gl.thread && (thread->command_mapping || thread->command_capacity))
        return FM_GL_ERROR_COMMAND_MAPPING_OCCUPIED;
    if (gl.view.full_repaint || gl.view.prepare_draw) tiled_targets[target] = 1;
    else target_layout(target, 1);
    /* The route must be live before the first surface object and EGL objects
     * are allocated: Focal's GL heap owns everything this context creates. */
    if (FM_GLContext_route(&gl.config.allocators) < 0)
        return FM_GL_ERROR_ROUTE_TABLE_FULL;
    if (!egl_bind_client_api(EGL_OPENGL_ES_API)) {
        FM_GLContext_unroute();
        return FM_GL_ERROR_BIND_GLES_API;
    }
    if (egl_query_current_backend_value()) {
        FM_GLContext_unroute();
        return FM_GL_ERROR_GLES_BACKEND_NOT_CURRENT;
    }
    if (!gl.thread) {
        gl.thread = thread;
        released = 0;
        result = create_context();
        if (!result) result = create_surfaces();
        if (result) {
            FM_GLContext_unroute();
            return result;
        }
    }
    if (!gl.pixmap_surfaces[target] ||
        !egl_make_current(gl.display, gl.pixmap_surfaces[target],
                          gl.pixmap_surfaces[target], gl.context)) {
        FM_GLContext_unroute();
        return FM_GL_ERROR_BIND_PIXMAP_SURFACE;
    }
    if (thread->command_mapping) {
        if (gl.command_buffer && gl.command_buffer != thread->command_mapping) {
            FM_GLContext_unroute();
            return FM_GL_ERROR_COMMAND_MAPPING_CHANGED;
        }
        gl.command_buffer = thread->command_mapping;
    }
    return 0;
}

static int gl_has_command_cursor(void)
{
    struct gles_context *backend = gles_device_get_backend_object();
    return gl.command_buffer && gl.thread && backend && backend->commands &&
           backend->commands->cursor &&
           gl.thread->command_mapping == gl.command_buffer &&
           gl.thread->command_capacity;
}

/* View destruction, EGL teardown and cache release all run on the VGLIB task. */
static int release_private(void)
{
    int error = 0;
    unsigned int index;
    void *surface = 0;
    struct egl_binding_display *display = egl_find_native_display(egl_get_runtime(), gl.display);
    /* Stock can terminate the shared EGL display while the mod's BSS
     * survives. An absent handle is already released; its address may now
     * belong to another allocation and must never be dereferenced. */
    int context_live = display && display->configuration.initialized &&
        gl.context && egl_registry_contains(&display->contexts, gl.context);
    for (index = 0; index < 3; ++index)
        if (gl.pixmap_surfaces[index] && (!display || !display->configuration.initialized ||
            !egl_registry_contains(&display->surfaces, gl.pixmap_surfaces[index])))
            gl.pixmap_surfaces[index] = 0;
    if (!context_live) {
        gl.context = 0;
        gl.view_started = 0;
        gl.scale_texture = gl.scale_framebuffer = 0;
    }
    for (index = 0; index < 3 && !surface; ++index)
        surface = gl.pixmap_surfaces[index];
    if (gl.context && surface && egl_make_current(gl.display, surface, surface, gl.context)) {
        if (gl.view_started && gl.view.destroy) gl.view.destroy(gl.view.context);
        gl.view_started = 0;
        destroy_scale_target();
        if (gl_has_command_cursor()) gles_finish();
    }
    if (display && display->configuration.initialized &&
        !egl_make_current(gl.display, 0, 0, 0)) error = FM_GL_ERROR_UNBIND_PRIVATE_CONTEXT;
    for (index = 0; index < 3; ++index) {
        if (!gl.pixmap_surfaces[index]) continue;
        if (!egl_destroy_registered_surface(gl.display, gl.pixmap_surfaces[index])) {
            if (!error) error = FM_GL_ERROR_DESTROY_PIXMAP_SURFACE;
        } else {
            gl.pixmap_surfaces[index] = 0;
        }
    }
    if (gl.context) {
        if (!egl_destroy_registered_context(gl.display, gl.context)) {
            if (!error) error = FM_GL_ERROR_DESTROY_CONTEXT;
        }
        else gl.context = 0;
    }
    /* bind_private requires the VGLIB thread's GLES command mapping to be
     * empty before our first bind, so whatever mapping it holds now came from
     * our contexts: the frame context's, or the one a vector atlas pbuffer
     * bind left. Release it, or the next open (a reinstalled mod's) finds the
     * mapping occupied. */
    if (context_live && gl.thread && gl.thread == gles_device_get_backend_object() &&
        gl.thread->command_mapping) {
        graphics_release_buffer_mapping(gl.thread->command_mapping);
        gl.thread->command_mapping = 0;
        gl.thread->command_capacity = 0;
    } else if (context_live && gl.command_buffer && !gl.thread) {
        if (!error) error = FM_GL_ERROR_RELEASE_COMMAND_MAPPING;
    }
    gl.command_buffer = 0;
    gl.thread = 0;
    gl.configuration = 0;
    released = 1;
    return error;
}

static void release_display(void)
{
    unsigned int index;
    shown_pixels = 0;
    if (layer >= 0) { x70_compositor_layer_destroy(layer); layer = -1; }
    for (index = 0; index < 3; ++index) {
        if (targets[index] && pixel_band && tiled_targets[index] &&
            !(gl.view.prepare_draw && extra_buffer && index == 2))
            target_layout(index, 0);
    }
    destroy_records();
    /* Release what this display allocated, never the caller's storage: a
     * caller's part that is too small for the view falls back to these. */
    if (pixel_band_allocation)
        graphics_release_heap_address(pixel_band_allocation);
    pixel_band = 0;
    pixel_band_allocation = 0;
    if (extra_buffer_allocation)
        graphics_release_heap_address(extra_buffer_allocation);
    extra_buffer_allocation = 0;
    extra_buffer = 0;
    targets[0] = targets[1] = targets[2] = 0;
    gl.stock_pixmaps[0] = gl.stock_pixmaps[1] = 0;
}

/* Stock's two buffers for the output it shows now; 0 when it has none. */
static int stock_targets(unsigned int *buffers[2], void *pixmaps[2],
                         unsigned int *width, unsigned int *height)
{
    unsigned int other_width = 0, other_height = 0;
    buffers[0] = x70_compositor_stock_buffer(0, &pixmaps[0], width, height);
    buffers[1] = x70_compositor_stock_buffer(1, &pixmaps[1], &other_width, &other_height);
    return buffers[0] && buffers[1] && other_width == *width && other_height == *height &&
        *width && *height && !((*width | *height) & 7u);
}

/* VGLIB task, hidden, between frames: the same memory as targets of the size
 * stock's output has now. The context and everything the view made in it stay. */
static int resize_targets(void)
{
    struct FM_GLBinding owner;
    unsigned int *buffers[2], width, height, index;
    void *pixmaps[2];
    int result = 0;
    vglib_lock();
    if (current->context_lost || gl_visible || x70_compositor_state() != X70_COMPOSITOR_CLOSED ||
        !stock_targets(buffers, pixmaps, &width, &height)) {
        vglib_unlock();
        return 0;
    }
    save_binding(&owner);
    backing_drawn = 0;
    if (FM_GLContext_route(&gl.config.allocators) < 0) result = FM_GL_ERROR_ROUTE_TABLE_FULL;
    else if (!egl_bind_client_api(EGL_OPENGL_ES_API)) result = FM_GL_ERROR_BIND_GLES_API;
    for (index = 0; index < 3 && !result; ++index) {
        if (!gl.pixmap_surfaces[index]) continue;
        if (!egl_destroy_registered_surface(gl.display, gl.pixmap_surfaces[index]))
            result = FM_GL_ERROR_DESTROY_PIXMAP_SURFACE;
        else gl.pixmap_surfaces[index] = 0;
    }
    if (!result) {
        destroy_records();
        for (index = 0; index < 2; ++index) {
            targets[index] = buffers[index];
            gl.stock_pixmaps[index] = pixmaps[index];
        }
        stats.width = stats.render_width = width;
        stats.height = stats.render_height = height;
        invalidate_exports();
        x70_compositor_layer_destroy(layer);
        layer = x70_compositor_layer_create(targets[0], width * 4u, width, height);
        result = layer < 0 ? FM_GL_ERROR_COMPOSITOR_LAYER_CREATE : create_surfaces();
    }
    if (restore_binding(&owner) && !result) result = FM_GL_ERROR_RESTORE_FRAME_BINDING;
    vglib_unlock();
    if (!result && gl.view.resized) gl.view.resized(gl.view.context, width, height);
    return result;
}

static int post_open_poll(void)
{
    poll_display = current;
    if (__sync_bool_compare_and_swap(&open_poll_queued, 0, 1) && x70_menu_post(open_poll)) {
        open_poll_queued = 0;
        return FM_GL_ERROR_OPEN_POLL_POST;
    }
    return 0;
}
static void post_close_poll(void)
{
    poll_display = current;
    if (__sync_bool_compare_and_swap(&close_poll_queued, 0, 1) && x70_menu_post(close_poll)) {
        close_poll_queued = 0;
        if (!stats.error) stats.error = FM_GL_ERROR_CLOSE_POLL_POST;
    }
}

static void follow_up_poll(void);
static int post_follow_up(void)
{
    poll_display = current;
    if (__sync_bool_compare_and_swap(&current->follow_up_queued, 0, 1) &&
        x70_menu_post(follow_up_poll)) {
        current->follow_up_queued = 0;
        return -1;
    }
    return 0;
}

static void fail_frame(int error);
static int queue_render(void)
{
    enum x70_compositor_state phase = x70_compositor_state();
    if (!gl_visible && session_state == FM_GL_RUNNING) {
        if (__sync_bool_compare_and_swap(&render_queued, 0, 1) &&
            x70_compositor_post_render(render, current)) {
            render_queued = 0;
            return -1;
        }
        return 0;
    }
    if (phase != X70_COMPOSITOR_ACTIVE && phase != X70_COMPOSITOR_OPENING) return -1;
    if (__sync_bool_compare_and_swap(&render_queued, 0, 1) && x70_compositor_request_render()) {
        render_queued = 0;
        return -1;
    }
    return 0;
}

static void run_next(enum FM_FrameNext next)
{
    if (next == FM_FRAME_REST || session_state != FM_GL_RUNNING) return;
    if (next == FM_FRAME_ASK_UI ? post_follow_up() : queue_render())
        fail_frame(FM_GL_ERROR_FRAME_RENDER_QUEUE);
}

/* A compositor that is opening or closing refuses the post; the request stays
 * for the next boundary. */
static void run_next_or_wait(enum FM_FrameNext next)
{
    if (next == FM_FRAME_POST) (void)queue_render();
    else run_next(next);
}

static void count_second(unsigned int now, const unsigned int stamps[5])
{
    unsigned int i;
    unsigned int *means[4] = {&stats.bind_t, &stats.submit_t, &stats.draw_t,
                              &stats.restore_t};
    gl.second_frames++;
    gl.total_ms_sum += stamps[4] - stamps[0];
    for (i = 0; i < 4; ++i) gl.stage_sum[i] += stamps[i + 1] - stamps[i];
    if (now - gl.second_ms < 1000) return;
    stats.fps = gl.second_frames;
    stats.shown_fps = stats.flips - gl.second_flips;
    stats.total_ms = gl.total_ms_sum / gl.second_frames;
    for (i = 0; i < 4; ++i) {
        *means[i] = gl.stage_sum[i] * 10 / gl.second_frames;
        gl.stage_sum[i] = 0;
    }
    gl.second_flips = stats.flips;
    gl.second_frames = gl.total_ms_sum = 0;
    gl.second_ms = now;
}

/* A buffer neither shown in software/hardware nor waiting, or 3 if none.
 * Before a show's first frame the layer is hidden (output_frame), so the
 * buffer it points at is not on the panel: it is taken when stock's display,
 * which stays on the panel until then, holds the other one. */
static unsigned int free_target(void)
{
    unsigned int f = flip, i, unshown = 3;
    for (i = 0; i < stats.buffers; ++i) {
        if ((PENDING(f) && i == PENDING_INDEX(f)) ||
            (copy_target_plus1 && i == copy_target_plus1 - 1u) ||
            x70_compositor_scanout_uses(targets[i])) continue;
        if (targets[i] == shown_pixels || i == SHOWN(f)) {
            if (!stats.flips) unshown = i;
            continue;
        }
        return i;
    }
    return unshown;
}
/* Vsync waits for a free buffer; uncapped replaces the waiting frame. */
static unsigned int acquire_target(void)
{
    unsigned int target = free_target(), old;
    if (target != 3 || !uncapped) return target;
    do {
        old = flip;
        if (!PENDING(old)) return 3;
    } while (__sync_val_compare_and_swap(&flip, old, SHOWN(old)) != old);
    return PENDING_INDEX(old);
}
/* A full-repaint third buffer can finish while an older frame awaits
 * scanout. Retained draws already wait for that slot before drawing; their
 * publisher, including the input task's first resident frame, never polls. */
static void wait_for_pending_scanout(void)
{
    unsigned int waits;
    for (waits = 0; !uncapped && PENDING(flip) && waits < 50; ++waits)
        dispatch_delay_ticks(1);
}

/* Vsync shows every finished frame; uncapped shows the newest at refresh. */
static void publish_frame(unsigned int target)
{
    unsigned int old;
    do old = flip;
    while (__sync_val_compare_and_swap(&flip, old, SHOWN(old) | 4 | target << 3) != old);
}

/* A copy-engine IRQ identifies neither the export transaction nor its result.
 * Only a completed export releases this frame to the output clock. The draw
 * snapshot is free while the export waits. */
static int copy_frame(unsigned int target, unsigned int publish)
{
    int result;
    /* A hidden render binds the retained backing, target 2. Showing the
     * display during its draw does not turn that backing into scanout. */
    if (target >= stats.buffers) target = acquire_target();
    if (target >= stats.buffers) {
        gl.view.finish_draw(gl.view.context);
        gles_finish();
        if (gl.view.discarded) gl.view.discarded(gl.view.context);
        FM_GLDisplay_deferFrame(current);
        if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_EXPORT_DONE);
        return 0;
    }
    copy_target_plus1 = target + 1u;
    gl.view.finish_draw(gl.view.context);
    result = export_target(target);
    copy_target_plus1 = 0;
    if (!result && publish && gl_visible && session_state == FM_GL_RUNNING) {
        completed_damage = active_damage;
        frame_completed_ms = FM_TimerClock_milliseconds();
        publish_frame(target);
    }
    if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_EXPORT_DONE);
    return result;
}

static void fail_frame(int error)
{
    backing_drawn = 0;
    if (!stats.error) stats.error = error;
    failed = 1;
    continuous = 0;
    session_state = FM_GL_CLOSING;
    gl.close_started_ms = FM_TimerClock_milliseconds();
    post_close_poll();
}

static int valid_damage(const struct FM_GLDamage *damage)
{
    unsigned int i;
    if (damage->left < 0 || damage->top < 0 || damage->right < damage->left ||
        damage->bottom < damage->top || damage->right > (int)stats.width ||
        damage->bottom > (int)stats.height || damage->count > FM_GL_DAMAGE_RECTS) return 0;
    for (i = 0; i < damage->count; ++i) {
        const struct FM_Rect *r = &damage->rectangles[i];
        if (r->left < damage->left || r->top < damage->top ||
            r->right > damage->right || r->bottom > damage->bottom ||
            r->right <= r->left || r->bottom <= r->top) return 0;
    }
    return 1;
}

/* An unchanged frame is already visible. Bring the free linear buffer up
 * to date while no draw is requested, rather than charging its accumulated
 * history to the next input. Never publish this maintenance copy. */
static unsigned int idle_target(void)
{
    unsigned int target;
    if (!gl_visible || !gl.view.prepare_draw || !extra_buffer || requested || continuous ||
        active_damage.right != active_damage.left || active_damage.bottom != active_damage.top)
        return 3;
    target = free_target();
    if (target >= stats.buffers) return 3;
    const struct FM_GLDamage *missing = &missing_export[target];
    return missing->right > missing->left && missing->bottom > missing->top ? target : 3;
}

static int copy_idle_target(void)
{
    unsigned int target = idle_target();
    return target < stats.buffers ? export_target(target) : 0;
}

static int sync_idle_target(void)
{
    struct FM_GLBinding owner;
    int result;
    if (idle_target() >= stats.buffers) return 0;
    vglib_lock();
    if (current->context_lost) { vglib_unlock(); return 0; }
    save_binding(&owner);
    result = bind_private(2);
    if (!result) result = copy_idle_target();
    if (!egl_make_current(gl.display, 0, 0, 0) && !result)
        result = FM_GL_ERROR_UNBIND_FRAME_CONTEXT;
    if (restore_binding(&owner) && !result) result = FM_GL_ERROR_RESTORE_FRAME_BINDING;
    vglib_unlock();
    return result;
}

/* VGLIB, first task after a show: export the backing a hidden draw left
 * (already resolved to straight color, so opaque) and publish it. */
static int present_backing(void)
{
    struct FM_GLBinding owner;
    unsigned int target;
    int result;
    if (!gl_visible || !backing_drawn || stats.flips || PENDING(flip)) return 0;
    target = acquire_target();
    if (target >= stats.buffers) return 0;
    vglib_lock();
    if (current->context_lost) { vglib_unlock(); return 0; }
    save_binding(&owner);
    result = bind_private(2);
    if (!result) {
        active_damage = (struct FM_GLDamage){.opaque = 1};
        copy_target_plus1 = target + 1u;
        result = export_target(target);
        copy_target_plus1 = 0;
        active_damage = (struct FM_GLDamage){0};
    }
    if (!egl_make_current(gl.display, 0, 0, 0) && !result)
        result = FM_GL_ERROR_UNBIND_FRAME_CONTEXT;
    if (restore_binding(&owner) && !result) result = FM_GL_ERROR_RESTORE_FRAME_BINDING;
    vglib_unlock();
    if (result || session_state != FM_GL_RUNNING || !gl_visible) return result;
    completed_damage = (struct FM_GLDamage){0};
    frame_completed_ms = FM_TimerClock_milliseconds();
    publish_frame(target);
    stats.frames++;
    return 0;
}

/* GPU interrupt, first status read (before stock acknowledges the status and
 * wakes a waiter). Address 0x00bcdc30. Report engine progress while an export
 * waits, without attributing a status bit to a particular resource. Flags and
 * posts only: the view's frame_event is IRQ-safe. */
#define GL_GPU_COPY_STATUS (1u << 30)
#define GL_GPU_CLEAR_STATUS (1u << 31)
static unsigned int read_gpu_status(int index, unsigned int mode)
{
    unsigned int status = graphics_read_register_word(index);
    (void)mode;
#ifdef FM_GPU_CALIBRATION
    if (index == 0x34 && status) FM_GPU_interrupt(status);
#endif
    if (index == 0x34 && status && current && copy_target_plus1 && gl.view.frame_event) {
        if (status & GL_GPU_CLEAR_STATUS)
            gl.view.frame_event(gl.view.context, FM_GL_LIST_IRQ);
        if (status & GL_GPU_COPY_STATUS)
            gl.view.frame_event(gl.view.context, FM_GL_COPY_IRQ);
    }
    return status;
}
FM_HOOK_CALL(graphics_handle_register_interrupt, graphics_read_register_word, 1, read_gpu_status);

#ifdef FM_GPU_CALIBRATION
/* The USB job arms this once on an idle menu. Only output_frame advances
 * the schedule, when the exact pending buffer reaches the layer. */
enum {
    GPU_BLOCKS = 2 * FM_GPU_CASES,
    GPU_SAMPLES = 2 * (3 * 121 + (FM_GPU_CASES - 3) * 9)
};
X70_SHARED volatile unsigned int FM_GPU_request;
X70_SHARED volatile unsigned int FM_GPU_status[8];
X70_SHARED struct FM_GPU_Sample FM_GPU_samples[GPU_SAMPLES];
static unsigned int gpu_block, gpu_ordinal, gpu_captured;
static volatile unsigned int gpu_boundary_time, gpu_restoring;
static struct FM_GPU_Sample *volatile gpu_pending;
static unsigned int gpu_source[432];

static unsigned int gpu_rows(unsigned int kind)
{
    static const unsigned short heights[] = {8, 64, 240, 480};
    if (kind >= FM_GPU_COPY_8 && kind <= FM_GPU_COPY_480)
        return heights[kind - FM_GPU_COPY_8];
    return kind <= FM_GPU_OVER || kind == FM_GPU_FINISH || kind == FM_GPU_FLUSH ? 432 : 480;
}

static void gpu_done(unsigned int error)
{
    FM_GPU_request = 0;
    FM_GPU_status[2] = error;
    __sync_synchronize();
    FM_GPU_status[0] = error ? 3 : 2;
}

static int gpu_present(void)
{
    struct FM_GPU_Sample *s = gpu_pending;
    if (gpu_restoring) {
        gpu_restoring = 0;
        gpu_done(FM_GPU_status[2]);
        return 1;
    }
    if (!s) return 0;
    s->shown = FM_GPU_clock();
    s->shown_boundary = FM_GPU_status[3];
    gpu_pending = 0;
    FM_GPU_status[1]++;
    if (++gpu_ordinal == (s->kind <= FM_GPU_OVER ? 121u : 9u)) {
        gpu_ordinal = 0;
        gpu_block++;
    }
    return 1;
}

static int gpu_frame(unsigned int target, struct FM_GPU_Sample *s)
{
    unsigned int rows = 480;
    if (!gpu_captured) {
        const volatile unsigned int *pixels = shown_pixels;
        unsigned int y;
        for (y = 0; y < 432; ++y)
            gpu_source[y] = pixels[(48 + y) * 720 + 184];
        FM_GPU_status[5] = FM_GPU_clock();
        int error = FM_GPU_capture();
        FM_GPU_status[6] = FM_GPU_clock();
        if (error) return error;
        gpu_captured = 1;
    }
    if (s) {
        s->kind = gpu_block < FM_GPU_CASES ? gpu_block : GPU_BLOCKS - 1 - gpu_block;
        s->number = FM_GPU_status[1] + 1;
        s->block = gpu_block;
        s->ordinal = gpu_ordinal;
        s->target = target;
        if (!gpu_ordinal && s->kind <= FM_GPU_OVER) {
            int error = FM_GPU_restore();
            if (error) return error;
        } else rows = gpu_rows(s->kind);
        FM_GPU_active = s;
        __sync_synchronize();
        int error = FM_GPU_paint(s);
        s->issued = FM_GPU_clock();
        if (error) return error;
    } else {
        int error = FM_GPU_restore();
        if (error) return error;
    }
    /* Keep the production damage history and the native EGL type-3 path.
     * The actual band can include the other target's previous damage. */
    struct FM_GLDamage saved = active_damage;
    active_damage = (struct FM_GLDamage){.left = 0, .top = 480 - rows,
        .right = 720, .bottom = 480, .opaque = 1};
    int result = export_target(target);
    if (s) {
        s->exported = FM_GPU_clock();
        const volatile unsigned int *pixels = targets[target];
        s->marker = pixels[476 * 720 + 108];
        s->probe = pixels[48 * 720 + 184];
        s->expected_source = gpu_source[(5u * (s->ordinal + 1)) % 432];
    }
    active_damage = saved;
    return result;
}

/* The display session, binding and stock lock are shared with the normal
 * renderer. No work is eligible until the preceding buffer is consumed. */
static void gpu_step(void)
{
    if (FM_GPU_status[0] >= 2 || !gl_visible || !gl.view_started ||
        !gl.view.prepare_draw || !extra_buffer || !shown_pixels ||
        stats.width != 720 || stats.height != 480) {
        gpu_done(10);
        return;
    }
    unsigned int target = free_target();
    if (target >= stats.buffers) { FM_GPU_status[4]++; return; }
    if (FM_GPU_request != 1) FM_GPU_status[2] = 11;
    if (!gpu_captured && FM_GPU_status[2]) { gpu_done(FM_GPU_status[2]); return; }
    FM_GPU_status[0] = 1;
    struct FM_GPU_Sample *s = gpu_block < GPU_BLOCKS && !FM_GPU_status[2] ?
        &FM_GPU_samples[FM_GPU_status[1]] : 0;
    if (s) {
        s->boundary = FM_GPU_status[3];
        s->boundary_time = gpu_boundary_time;
        s->start = FM_GPU_clock();
    }
    struct FM_GLBinding owner;
    vglib_lock();
    if (s) s->locked = FM_GPU_clock();
    if (current->context_lost) {
        vglib_unlock();
        gpu_done(12);
        return;
    }
    save_binding(&owner);
    int result = bind_private(2);
    if (!result) {
        if (s) s->bound = FM_GPU_clock();
        result = gpu_frame(target, s);
        FM_GPU_active = 0;
        if (!s || result) {
            FM_GPU_release();
            gpu_captured = 0;
        }
        idle_pixmap_unbind = !result;
        if (!egl_make_current(gl.display, 0, 0, 0) && !result)
            result = FM_GL_ERROR_UNBIND_FRAME_CONTEXT;
        idle_pixmap_unbind = 0;
    }
    if (restore_binding(&owner) && !result) result = FM_GL_ERROR_RESTORE_FRAME_BINDING;
    vglib_unlock();
    if (result) { gpu_done(result); return; }
    frame_completed_ms = FM_TimerClock_milliseconds();
    if (s) {
        s->ready = FM_GPU_clock();
        gpu_pending = s;
    } else gpu_restoring = 1;
    __sync_synchronize();
    publish_frame(target);
}
#endif

/* VGLIB task: one private-context frame or a requested teardown. */
static void render_on_stack(void *context)
{
    struct FM_GLBinding owner;
    unsigned int target, stamps[5];
    int result = 0, empty_frame = 0, draw_released = 0, published = 0;
    (void)context;
    render_queued = 0;
    if (session_state == FM_GL_CLOSING) {
        current->context_lost = 0;
        if (private_live()) {
            vglib_lock();
            save_binding(&owner);
            result = egl_bind_client_api(EGL_OPENGL_ES_API) ? release_private() :
                FM_GL_ERROR_BIND_GLES_FOR_RELEASE;
            if (restore_binding(&owner) && !result) result = FM_GL_ERROR_RESTORE_OWNER_BINDING;
            vglib_unlock();
        }
        released = 1;
        if (result) fail_frame(result);
        return;
    }
    /* FM_GLDisplay_contextLost: the context must not be bound again. Checked
     * again under the lock, which the platform's release also takes. */
    if (current->context_lost) return;
    if (initializing && session_state == FM_GL_OPENING) {
        vglib_lock();
        if (current->context_lost) { vglib_unlock(); return; }
        save_binding(&owner);
        result = bind_private(2);
        if (!result) {
            gl.view_started = 1;
            released = 0;
            result = create_scale_target();
            if (!result) result = gl.view.create(gl.view.context);
            gles_finish();
            if (!egl_make_current(gl.display, 0, 0, 0) && !result)
                result = FM_GL_ERROR_UNBIND_FRAME_CONTEXT;
        }
        if (restore_binding(&owner) && !result)
            result = FM_GL_ERROR_RESTORE_FRAME_BINDING;
        vglib_unlock();
        initializing = 0;
        if (result) fail_frame(result);
        else if (__sync_bool_compare_and_swap(&session_state, FM_GL_OPENING, FM_GL_RUNNING)) {
            if (gl.view.initialized) gl.view.initialized(gl.view.context);
        } else if (session_state == FM_GL_CLOSING) {
            /* A close can arrive while create runs on VGLIB. Do not revive
             * the view; ensure its newly created resources are retired. */
            (void)x70_compositor_post_render(render, current);
        }
        return;
    }
    if (session_state != FM_GL_RUNNING) return;
    if (resize_wanted) {
        result = resize_targets();
        __sync_lock_release(&resize_wanted);
        if (result) { fail_frame(result); return; }
    }
    if (gl.view.prepare_draw && (PENDING(flip) || output_updating)) return;
    unsigned int after_present = __sync_lock_test_and_set(&presentation_pending, 0);
    if (after_present && gl.view.after_present) gl.view.after_present(gl.view.context);
    if (session_state != FM_GL_RUNNING) return;
#ifdef FM_GPU_CALIBRATION
    if (FM_GPU_request) { gpu_step(); return; }
#endif
    /* This task follows an output boundary, leaving a full refresh for the
     * idle transfer. Input requests always take precedence. */
    if (after_present && !requested) {
        result = sync_idle_target();
        if (result) { fail_frame(result); return; }
    }
    if (__sync_lock_test_and_set(&present_retained, 0)) {
        current->outcome = FM_FRAME_DREW;
        result = present_backing();
        if (result) fail_frame(result);
        /* A requested draw follows this frame's flip (output_frame). */
        return;
    }
    if (gl.view_started && !continuous && !requested) return;
    released = 0;
    target = gl_visible ? acquire_target() : 2;
    if (target == 3) return;
    __sync_lock_test_and_set(&requested, 0);
    current->outcome = FM_FRAME_EMPTY;
    stamps[0] = FM_TimerClock_milliseconds();
    if (gl.view.prepare_draw) {
        active_damage = (struct FM_GLDamage){.left = 0, .top = 0, .right = stats.width, .bottom = stats.height};
        result = gl.view.prepare_draw(gl.view.context, &active_damage);
        if (result > 0) { requested = 1; return; }
        if (result < 0) { fail_frame(result); return; }
        if (!valid_damage(&active_damage)) {
            gl.view.finish_draw(gl.view.context);
            fail_frame(FM_GL_ERROR_INVALID_FRAME_DAMAGE);
            return;
        }
    }
    vglib_lock();
    if (current->context_lost) {
        vglib_unlock();
        if (gl.view.prepare_draw) gl.view.finish_draw(gl.view.context);
        return;
    }
    save_binding(&owner);
    result = bind_private(gl.view.prepare_draw && extra_buffer ? 2 : target);
    stamps[1] = stamps[2] = stamps[3] = stamps[4] = FM_TimerClock_milliseconds();
    if (!result) {
        if (!gl.view_started) {
            if (!gl.view.create) result = FM_GL_ERROR_MISSING_CREATE_CALLBACK;
            else {
                gl.view_started = 1;
                result = create_scale_target();
                if (!result) result = gl.view.create(gl.view.context);
                if (result >= 0) result = 0;
            }
        }
        if (!result) {
            gles_get_current_error();
            if (gl.scale_framebuffer)
                gles_bind_framebuffer(GL_FRAMEBUFFER, gl.scale_framebuffer);
            gles_viewport(0, 0, (int)stats.render_width, (int)stats.render_height);
            if (gl.scale_framebuffer) {
                gles_clear_color_float(0, 0, 0, 0);
                gles_clear(GL_COLOR_BUFFER_BIT);
            }
            draw_deferred = 0;
            painted_count = FM_GL_PAINTED_RECTS + 1u;
            gl.view.draw(gl.view.context, stamps[0]);
            /* Whole 8 x 8 tiles convert by runs; inside the damage the
             * extra pixels are transparent black. */
            if (gl.view.painted) painted_count = gl.view.painted(gl.view.context, 8u, painted);
            stamps[2] = FM_TimerClock_milliseconds();
            empty_frame = gl.view.prepare_draw &&
                (active_damage.right == active_damage.left ||
                 active_damage.bottom == active_damage.top);
            if (gl.view.prepare_draw && !valid_damage(&active_damage))
                result = FM_GL_ERROR_INVALID_FRAME_DAMAGE;
            else if (draw_deferred) {
                /* Asset preparation did not paint a frame. Drain its uploads
                 * after releasing the snapshot, without resolving old color
                 * storage or exporting a scanout that will never publish. */
                if (gl.view.prepare_draw) {
                    gl.view.finish_draw(gl.view.context);
                    draw_released = 1;
                }
                gles_finish();
                if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_GPU_DONE);
            } else if (!empty_frame) {
                unsigned int retained_export = gl_visible && gl.view.prepare_draw && extra_buffer;
                if (gl.scale_framebuffer) present_scale_target();
                if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_SUBMIT);
                /* The retained export waits for drawing before reading its
                 * backing. Release the snapshot first so the UI task can lay
                 * out the next frame during that wait and export. */
                if (retained_export) {
                    /* Publish after the export returns, before GPU_DONE can
                     * wake the next layout. Engine IRQs remain progress hints. */
                    published = !draw_deferred && session_state == FM_GL_RUNNING;
                    result = copy_frame(target, published);
                    draw_released = 1;
                }
                else {
                    gles_finish();
                    if (gl.view.premultiplied_alpha && gl.view.prepare_draw && extra_buffer)
                        resolve_damage();
                }
                stamps[3] = FM_TimerClock_milliseconds();
                stats.last_draw_ms = stamps[3] - stamps[2];
                frame_completed_ms = stamps[3];
                if (retained_export) {
                    published = published && !result && gl_visible &&
                        session_state == FM_GL_RUNNING;
                    if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_GPU_DONE);
                } else {
                    if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_GPU_DONE);
                    if (gl_visible) {
                        if (gl.view.prepare_draw && extra_buffer && target >= stats.buffers)
                            target = acquire_target();
                        if (target < stats.buffers) result = export_target(target);
                        else {
                            if (gl.view.discarded) gl.view.discarded(gl.view.context);
                            FM_GLDisplay_deferFrame(current);
                        }
                    }
                    if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_EXPORT_DONE);
                }
            }
            stats.gl_error = gles_get_current_error();
            idle_pixmap_unbind = !result;
            if (!egl_make_current(gl.display, 0, 0, 0) && !result)
                result = FM_GL_ERROR_UNBIND_FRAME_CONTEXT;
            idle_pixmap_unbind = 0;
        }
    }
    if (result) {
        stats.egl_error = egl_get_error();
        if (egl_bind_client_api(EGL_OPENGL_ES_API)) release_private();
        released = 1;
    } else if (session_state == FM_GL_CLOSING) {
        int cleanup = release_private();
        if (cleanup) result = cleanup;
        released = 1;
    }
    if (restore_binding(&owner) && !result) result = FM_GL_ERROR_RESTORE_FRAME_BINDING;
    vglib_unlock();
    if (gl.view.prepare_draw && !draw_released) gl.view.finish_draw(gl.view.context);
    if (result) { fail_frame(result); return; }
    if (session_state != FM_GL_RUNNING) {
        post_close_poll();
        return;
    }
    if (draw_deferred) return;
    if (empty_frame) {
        if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_EMPTY_FRAME);
        /* The requested content is already on screen. Acknowledge its
         * revision so the producer can advance without scheduling a flip. */
        if (gl_visible) {
            if (gl.view.presented) gl.view.presented(gl.view.context);
            /* Keep animation production paced by the output boundary even
             * when quantized geometry has not changed this frame. */
            if (gl.view.after_present) __sync_lock_test_and_set(&empty_presentation, 1);
        }
        return;
    }
    stamps[4] = FM_TimerClock_milliseconds();
    if (!published) {
        if (gl.view.prepare_draw) completed_damage = active_damage;
        if (gl_visible) {
            if (!gl.view.prepare_draw) wait_for_pending_scanout();
            if (target < stats.buffers) publish_frame(target);
            else {
                if (gl.view.discarded) gl.view.discarded(gl.view.context);
                FM_GLDisplay_deferFrame(current);
            }
        }
    }
    if (gl.view.prepare_draw && extra_buffer) backing_drawn = 1;
    stats.frames++;
    count_second(stamps[4], stamps);
    current->outcome = FM_FRAME_DREW;
}

static void begin_render(void)
{
    current->render_task = dispatch_current_task();
    current->outcome = FM_FRAME_WAITED;
    FM_FrameSchedule_begin(&current->schedule);
}

static void end_render(void)
{
    const enum FM_FrameOutcome outcome = current->outcome;
    /* The boundary can pass between a frame's flip and here. */
    const int unpaced = !gl.view.prepare_draw || uncapped || !PENDING(flip);
    const enum FM_FrameNext next = FM_FrameSchedule_end(&current->schedule, outcome, gl_visible,
        continuous || presentation_pending, unpaced, FM_TimerClock_milliseconds());
    if (outcome == FM_FRAME_WAITED) run_next_or_wait(next);
    else run_next(next);
}

/* Stock allocates 0x1000 bytes for VGLIB. Keep its task and thread binding,
 * but run the EGL/GLES call chain on a dedicated aligned stack. */
static void render(void *context)
{
    unsigned int index;
    unsigned char *guard;
    unsigned char *stack_top;
    if (context) current = context;
    guard = render_stack;

    if (!__sync_bool_compare_and_swap(&rendering, 0, 1)) {
        render_queued = 0;
        requested = 1;
        return;
    }
    begin_render();
    stack_top = guard + GL_RENDER_STACK_SIZE;
    FM_Tasks_callOnStack(stack_top, render_on_stack, context);
    for (index = 0; index < GL_RENDER_STACK_GUARD_SIZE; ++index)
        if (guard[index] != GL_RENDER_STACK_GUARD_BYTE) {
            __sync_lock_release(&rendering);
            fail_frame(FM_GL_ERROR_RENDER_STACK_GUARD);
            return;
        }
    end_render();
}

/* Output timing context: publish the newest finished buffer. */
static void output_frame(unsigned int now, void *context)
{
    static const struct x70_compositor_view full = {0, 0, 0, 0, 0, 0, 128, 1};
    struct x70_compositor_view view = full;
    unsigned int old;
    if (context) current = context;
    now = FM_TimerClock_milliseconds();
    current->schedule.at_boundary = 1;
    __sync_synchronize();
#ifdef FM_GPU_CALIBRATION
    if (FM_GPU_request) {
        FM_GPU_status[3]++;
        gpu_boundary_time = FM_GPU_clock();
    }
#endif
    if (gl.view.frame_event) gl.view.frame_event(gl.view.context, FM_GL_OUTPUT_BOUNDARY);
    output_updating = 1;
    __sync_synchronize();
    if (output_ms && now != output_ms) output_period_ms = now - output_ms;
    output_ms = now;
    do {
        old = flip;
        if (!PENDING(old)) break;
    } while (__sync_val_compare_and_swap(&flip, old, PENDING_INDEX(old)) != old);
    if (PENDING(old)) {
        shown_pixels = targets[PENDING_INDEX(old)];
        x70_compositor_layer_contents(layer, shown_pixels);
        /* Our frame is on the layer: stock may publish its OSD again. */
        x70_compositor_release_stock_output();
        stats.last_flip_wait_ms = now - frame_completed_ms;
        stats.flips++;
#ifdef FM_GPU_CALIBRATION
        if (!gpu_present())
#endif
        {
            if (gl.view.presented) gl.view.presented(gl.view.context);
            if (gl.view.after_present) __sync_lock_test_and_set(&presentation_pending, 1);
        }
    }
    view.width = stats.width;
    view.height = stats.height;
    /* The layer shows from this show's first frame: before it, its buffer
     * is one of stock's that it has not drawn, and the compositor keeps
     * stock's display on the panel instead. */
    view.visible = stats.flips != 0;
    x70_compositor_layer_set(layer, &view);
    __sync_synchronize();
    output_updating = 0;
    if (__sync_lock_test_and_set(&empty_presentation, 0))
        __sync_lock_test_and_set(&presentation_pending, 1);
    /* VGLIB runs after this IRQ's compositor publisher has written the new
     * source. The old hardware source is still protected here; defer target
     * acquisition to the queued task rather than missing the next frame. */
#ifdef FM_GPU_CALIBRATION
    if (FM_GPU_request && !rendering) {
        current->schedule.at_boundary = 0;
        queue_render();
        return;
    }
#endif
    run_next_or_wait(FM_FrameSchedule_boundary(&current->schedule, continuous || presentation_pending, now));
}

static void enter_failed(void)
{
    session_state = FM_GL_FAILED;
    if (gl.view.display_failed) gl.view.display_failed(gl.view.context);
}

static void finish_open(int error)
{
    x70_compositor_release_timing();
    stats.error = error;
    stats.egl_error = egl_get_error();
    failed = 1;
    released = 1;
    x70_compositor_render_exclusive(0, 0);
    if (x70_compositor_state() == X70_COMPOSITOR_CLOSED) {
        release_display();
        enter_failed();
    } else {
        gl.close_started_ms = FM_TimerClock_milliseconds();
        session_state = FM_GL_CLOSING;
        post_close_poll();
    }
}

static void open_poll(void)
{
    enum x70_compositor_state state;
    if (poll_display) current = poll_display;
    open_poll_queued = 0;
    if (session_state != FM_GL_OPENING) return;
    state = x70_compositor_state();
    if (state == X70_COMPOSITOR_ACTIVE) {
        session_state = FM_GL_RUNNING;
        if (queue_render()) fail_frame(FM_GL_ERROR_INITIAL_RENDER_QUEUE);
    } else if (state == X70_COMPOSITOR_CLOSED || state == X70_COMPOSITOR_CLOSING) {
        finish_open(FM_GL_ERROR_COMPOSITOR_OPEN);
    } else {
        dispatch_delay_ticks(2);
        if (post_open_poll()) finish_open(FM_GL_ERROR_OPEN_POLL_POST);
    }
}

/* UI task, after what else waited for it: the draw. */
static void follow_up_draw(void)
{
    if (poll_display) current = poll_display;
    const enum FM_FrameNext next = FM_FrameSchedule_due(&current->schedule, FM_TimerClock_milliseconds());
    current->follow_up_queued = 0;
    run_next(next);
}
static void follow_up_failed(void)
{
    current->follow_up_queued = 0;
    if (session_state == FM_GL_RUNNING) fail_frame(FM_GL_ERROR_FRAME_RENDER_QUEUE);
}
static void follow_up_due(void)
{
    if (x70_menu_post(follow_up_draw)) follow_up_failed();
}
FM_WORK_DEFINE(gl_display_follow_up, follow_up_due, FM_PHASE_MAIN);

/* UI task: the last draw left no time for this task, or was hidden and asked
 * for another. The time is for the tasks below this one, so a timer ends it:
 * asleep here, this task would take a key press up to 10 ms late, after every
 * draw. The timer is started here because an output boundary, an interrupt,
 * must not. */
static void follow_up_poll(void)
{
    if (poll_display) current = poll_display;
    if (FM_Work_scheduleAfter(&gl_display_follow_up, FM_FRAME_GAP_MS) < 0) follow_up_failed();
}

static void close_poll(void)
{
    enum x70_compositor_state state;
    if (poll_display) current = poll_display;
    x70_compositor_release_timing();
    x70_compositor_hold_stock(0);
    close_poll_queued = 0;
    state = x70_compositor_state();
    if (!released || rendering) {
        if (FM_TimerClock_milliseconds() - gl.close_started_ms >= 2000) {
            if (!stats.error) stats.error = FM_GL_ERROR_CLOSE_TIMEOUT;
            failed = 1;
        }
        if (!released) x70_compositor_post_render(render, current);
        dispatch_delay_ticks(2);
        post_close_poll();
        return;
    }
    if (state == X70_COMPOSITOR_OPENING) {
        dispatch_delay_ticks(2);
        post_close_poll();
        return;
    }
    if (state == X70_COMPOSITOR_ACTIVE) {
        x70_compositor_render_exclusive(0, 0);
        session_state = FM_GL_CLOSING;
        x70_compositor_close();
        dispatch_delay_ticks(2);
        post_close_poll();
        return;
    }
    if (state == X70_COMPOSITOR_CLOSING) {
        dispatch_delay_ticks(2);
        post_close_poll();
        return;
    }
    x70_compositor_render_exclusive(0, 0);
    release_display();
    if (failed) enter_failed();
    else session_state = FM_GL_CLOSED;
}

static int open_gl(const struct FM_GLView *view, const struct FM_GLContextConfig *config,
                   unsigned int hidden)
{
    unsigned int width = 0, height = 0;
    unsigned int *buffers[2];
    unsigned int opens = stats.opens + 1u;
    int result;
    if (!view || !view->create || !view->draw ||
        (view->prepare_draw && (!view->finish_draw || !view->discarded)) ||
        (hidden && !view->prepare_draw) ||
        (view->premultiplied_alpha && !view->prepare_draw && !view->full_repaint))
        return FM_GL_ERROR_INVALID_VIEW;
    if (session_state != FM_GL_CLOSED && session_state != FM_GL_FAILED)
        return FM_GL_ERROR_SESSION_BUSY;
    if (x70_compositor_state() != X70_COMPOSITOR_CLOSED)
        return FM_GL_ERROR_COMPOSITOR_BUSY;
    /* Cached and whole cache lines: the stack shares no line with a peer. */
    if (current->storage_render_stack &&
        current->storage_render_stack_bytes >= GL_RENDER_STACK_SIZE)
        render_stack = current->storage_render_stack;
    /* A caller without storage of its own (Focal's arena has it): the object heap. */
    if (!render_stack) render_stack = x70_malloc(GL_RENDER_STACK_SIZE);
    if (!render_stack) return FM_GL_ERROR_RENDER_STACK_ALLOC;
    gl = (struct gl_session){0};
    gl.config = config ? *config : (struct FM_GLContextConfig){0};
    if (FM_GLContext_registerAllocators(&gl.config.allocators) < 0)
        return FM_GL_ERROR_ROUTE_TABLE_FULL;
    gl.view = *view;
    continuous = uncapped = render_queued = 0;
    current->schedule = (struct FM_FrameSchedule){0};
    current->follow_up_queued = 0;
    output_ms = output_period_ms = output_updating = presentation_pending = 0;
    open_poll_queued = close_poll_queued = 0;
    resize_wanted = 0;
    failed = 0;
    gl_visible = !hidden;
    initializing = hidden;
    released = 1;
    stats = (struct FM_GLStats){.opens = opens};
    frame_completed_ms = 0;
    session_state = FM_GL_OPENING;
    memset(render_stack, GL_RENDER_STACK_SENTINEL_BYTE, GL_RENDER_STACK_SIZE);
    memset(render_stack, GL_RENDER_STACK_GUARD_BYTE, GL_RENDER_STACK_GUARD_SIZE);
    if (!stock_targets(buffers, gl.stock_pixmaps, &width, &height)) {
        finish_open(FM_GL_ERROR_NO_STOCK_BUFFERS);
        return FM_GL_ERROR_NO_STOCK_BUFFERS;
    }
    targets[0] = buffers[0];
    targets[1] = buffers[1];
    stats.width = width;
    stats.height = height;
    if (current->storage_pixel_band &&
        current->storage_pixel_band_bytes >= width * 16 * 4)
        pixel_band = current->storage_pixel_band;
    else
        pixel_band_allocation = graphics_allocate_locked(width * 16 * 4, ~127u);
    if (pixel_band_allocation)
        pixel_band = (unsigned char *)(pixel_band_allocation | GL_DISPLAY_UNCACHED_ALIAS);
    if (!pixel_band) {
        finish_open(FM_GL_ERROR_PIXEL_BAND_ALLOC);
        return FM_GL_ERROR_PIXEL_BAND_ALLOC;
    }
    tiled_targets[0] = tiled_targets[1] = tiled_targets[2] = 0;
    {
        unsigned int percent = view->render_scale_percent ?
            view->render_scale_percent : 100u;
        if (percent > 200u || (view->prepare_draw && percent != 100u)) {
            finish_open(FM_GL_ERROR_INVALID_RENDER_SCALE);
            return FM_GL_ERROR_INVALID_RENDER_SCALE;
        }
        stats.render_width = (width * percent + 50u) / 100u;
        stats.render_height = (height * percent + 50u) / 100u;
        if (!stats.render_width || !stats.render_height ||
            stats.render_width > 8192u || stats.render_height > 8192u) {
            finish_open(FM_GL_ERROR_INVALID_RENDER_SIZE);
            return FM_GL_ERROR_INVALID_RENDER_SIZE;
        }
    }
    stats.buffers = 2;
    invalidate_exports();
    exporting_target = 0;
    if (current->storage_retained &&
        current->storage_retained_bytes >= width * height * 4)
        extra_buffer = current->storage_retained;
    if (!extra_buffer && view->prepare_draw && !view->full_repaint) {
        extra_buffer_allocation = graphics_allocate_locked(width * height * 4, ~4095u);
        if (extra_buffer_allocation)
            extra_buffer = (unsigned int *)(extra_buffer_allocation | GL_DISPLAY_UNCACHED_ALIAS);
    }
    if (extra_buffer) {
        targets[2] = extra_buffer;
        if (!view->prepare_draw) stats.buffers = 3;
    } else if (view->prepare_draw && !view->full_repaint) {
        finish_open(FM_GL_ERROR_EXTRA_BUFFER_ALLOC);
        return FM_GL_ERROR_EXTRA_BUFFER_ALLOC;
    }
    gl.surface_count = view->prepare_draw && extra_buffer ? 3 : stats.buffers;
    flip = render_state.current_buffer & 1;
    shown_pixels = targets[flip];
    layer = x70_compositor_layer_create(targets[flip], width * 4, width, height);
    if (layer < 0) {
        layer = -1;
        finish_open(FM_GL_ERROR_COMPOSITOR_LAYER_CREATE);
        return FM_GL_ERROR_COMPOSITOR_LAYER_CREATE;
    }
    gl.display = (unsigned int)render_state.egl_display;
    gl.second_ms = FM_TimerClock_milliseconds();
    x70_compositor_render_exclusive(render, current);
    if (hidden) {
        if (!extra_buffer || x70_compositor_retain_timing() ||
            x70_compositor_post_render(render, current)) {
            finish_open(FM_GL_ERROR_INITIAL_RENDER_QUEUE);
            return FM_GL_ERROR_INITIAL_RENDER_QUEUE;
        }
        return 0;
    }
    result = x70_compositor_open(width, height, output_frame, current);
    if (result) {
        x70_compositor_render_exclusive(0, 0);
        finish_open(FM_GL_ERROR_COMPOSITOR_OPEN);
        return FM_GL_ERROR_COMPOSITOR_OPEN;
    }
    if (post_open_poll()) {
        finish_open(FM_GL_ERROR_OPEN_POLL_POST);
        return FM_GL_ERROR_OPEN_POLL_POST;
    }
    if (session_state == FM_GL_FAILED) return stats.error;
    return 0;
}

/* The library drives one display at a time. Another display's call while
 * one is live (opening, running, closing or rendering) is refused rather
 * than made current: switching would strand the live display's close poll
 * and frames, and its hide or close would end the live one's compositor
 * session. Focal retries its open on each stock frame while the boot screen
 * closes, for example. */
static int select_display(struct FM_GLDisplay *display)
{
    if (current && current != display &&
        (rendering || (session_state != FM_GL_CLOSED &&
                       (session_state != FM_GL_FAILED || private_live()))))
        return 0;
    current = display;
    return 1;
}

int FM_GLDisplay_open(struct FM_GLDisplay *display, const struct FM_GLView *view,
                      const struct FM_GLContextConfig *config,
                      const struct FM_GLDisplayStorage *storage, int hidden)
{
    int result;
    (void)storage;
    if (!select_display(display)) return FM_GL_ERROR_SESSION_BUSY;
    current->context_lost = 0;
    backing_drawn = present_retained = 0;
    layer = -1;
    take_storage(display, storage);
    result = open_gl(view, config, hidden ? 1u : 0u);
    if (!result && !hidden) presenting = display;
    return result;
}

int FM_GLDisplay_show(struct FM_GLDisplay *display)
{
    int result;
    if (!select_display(display)) return FM_GL_ERROR_SESSION_BUSY;
    if (session_state != FM_GL_RUNNING &&
        !(session_state == FM_GL_OPENING && initializing))
        return FM_GL_ERROR_SESSION_BUSY;
    if (gl_visible) return 0;
    if (x70_compositor_state() != X70_COMPOSITOR_CLOSED)
        return FM_GL_ERROR_COMPOSITOR_BUSY;
    /* Stock has used both linear buffers while hidden. The tiled backing
     * remains ours; the next export must replace the whole destination. */
    flip = x70_compositor_scanout_uses(targets[0]) ? 0u :
        x70_compositor_scanout_uses(targets[1]) ? 1u : render_state.current_buffer & 1u;
    shown_pixels = targets[flip];
    invalidate_exports();
    x70_compositor_layer_contents(layer, shown_pixels);
    presentation_pending = 0;
    /* No output boundary reached a hidden display: the first one after the
     * show starts the period count again. Measured from the last boundary
     * before the hide, the period was the time hidden (X-E2S: 3.5 s), and a
     * frame laid out for two periods ahead ran 7 s in the future, so Q's
     * 1.5 s hold timer fired on its first frame. */
    output_ms = 0;
    stats.frames = stats.flips = 0;
    completed_damage = (struct FM_GLDamage){0};
    /* A change of output ends the subscription; a show without it waits for
     * stock's render. */
    (void)x70_compositor_retain_timing();
    result = x70_compositor_open(stats.width, stats.height, output_frame, current);
    if (!result) {
        gl_visible = 1;
        presenting = display;
        stats.shows++;
    }
    return result;
}

int FM_GLDisplay_matchOutput(struct FM_GLDisplay *display)
{
    unsigned int *buffers[2], width, height;
    void *pixmaps[2];
    if (!select_display(display)) return FM_GL_ERROR_SESSION_BUSY;
    /* A shown display has its output's size. */
    if ((session_state != FM_GL_RUNNING && session_state != FM_GL_OPENING) || gl_visible) return 0;
    /* Stock changes its buffers with the first frame it draws after its
     * output changed. */
    if (resize_wanted || vglib_api_get_mode() != render_state.current_source) return 1;
    /* An output without stock buffers (HDMI) is shown over as it is. */
    if (!stock_targets(buffers, pixmaps, &width, &height)) return 0;
    if (width == stats.width && height == stats.height) return 0;
    /* The output changed while the display opened. */
    if (session_state != FM_GL_RUNNING) return 1;
    if (!gl.view.prepare_draw || !extra_buffer ||
        current->storage_retained_bytes < width * height * 4u)
        return FM_GL_ERROR_EXTRA_BUFFER_ALLOC;
    if (current->storage_pixel_band_bytes < width * 16u * 4u) return FM_GL_ERROR_PIXEL_BAND_ALLOC;
    if (x70_compositor_state() != X70_COMPOSITOR_CLOSED) return 1;
    __sync_lock_test_and_set(&resize_wanted, 1);
    return queue_render() ? FM_GL_ERROR_FRAME_RENDER_QUEUE : 1;
}

void FM_GLDisplay_hide(struct FM_GLDisplay *display)
{
    unsigned int old;
    if (!select_display(display)) return;
    x70_compositor_hold_stock(0);
    gl_visible = 0;
    if (presenting == display) presenting = 0;
    continuous = requested = 0;
    presentation_pending = 0;
    empty_presentation = 0;
    /* A render request still queued at hide is retired by the compositor
     * without calling render while it is closed. Forget it, or the next
     * visible request sees it queued and never posts again. */
    render_queued = 0;
    /* A hidden layer has no output callback to consume a pending flip.
     * Discard that publication so its next hidden redraw can use the backing. */
    do old = flip;
    while (__sync_val_compare_and_swap(&flip, old, SHOWN(old)) != old);
    x70_compositor_close();
}

int FM_GLDisplay_hidden(const struct FM_GLDisplay *display)
{
    struct FM_GLDisplay *saved = current;
    int result;
    current = (struct FM_GLDisplay *)display;
    result = !gl_visible && x70_compositor_state() == X70_COMPOSITOR_CLOSED;
    current = saved;
    return result;
}

void FM_GLDisplay_contextLost(struct FM_GLDisplay *display)
{
    __sync_lock_test_and_set(&display->context_lost, 1);
}

void FM_GLDisplay_close(struct FM_GLDisplay *display)
{
    if (!select_display(display)) return;
    x70_compositor_hold_stock(0);
    gl_visible = 0;
    if (presenting == display) presenting = 0;
    if (session_state == FM_GL_CLOSED) return;
    if (session_state == FM_GL_FAILED) {
        if (!private_live()) {
            session_state = FM_GL_CLOSED;
            return;
        }
        /* A failed frame can leave the context, surfaces or the VGLIB
         * thread's command mapping behind; release them on VGLIB as a
         * normal close does, or the next open finds the mapping occupied. */
        released = 0;
        failed = 0;
    }
    continuous = requested = 0;
    if (session_state != FM_GL_CLOSING) {
        session_state = FM_GL_CLOSING;
        gl.close_started_ms = FM_TimerClock_milliseconds();
    }
    /* Return the windows at the next boundary, independently of EGL cleanup.
     * The private context and its buffers stay alive until VGLIB retires it. */
    x70_compositor_close();
    if (!released) x70_compositor_post_render(render, current);
    post_close_poll();
}

enum FM_GLDisplayState FM_GLDisplay_state(const struct FM_GLDisplay *display)
{
    struct FM_GLDisplay *saved = current;
    enum FM_GLDisplayState result;
    current = (struct FM_GLDisplay *)display;
    result = session_state;
    current = saved;
    return result;
}

int FM_GLDisplay_released(const struct FM_GLDisplay *display)
{
    struct FM_GLDisplay *saved = current;
    int result;
    current = (struct FM_GLDisplay *)display;
    result = session_state == FM_GL_CLOSED && !rendering && !private_live();
    current = saved;
    return result;
}

unsigned int FM_GLDisplay_presentationTime(const struct FM_GLDisplay *display,
                                           unsigned int periods_ahead)
{
    unsigned int now = FM_TimerClock_milliseconds();
    unsigned int period, last;
    struct FM_GLDisplay *saved = current;
    current = (struct FM_GLDisplay *)display;
    period = output_period_ms;
    last = output_ms;
    if (!period || session_state != FM_GL_RUNNING) {
        current = saved;
        return now;
    }
    now = now + period - (now - last) % period + periods_ahead * period;
    current = saved;
    return now;
}

void FM_GLDisplay_requestFrame(struct FM_GLDisplay *display)
{
    if (!select_display(display)) return;
    /* A simultaneous post coalesces in queue_render. */
    run_next(FM_FrameSchedule_request(&current->schedule,
        rendering && dispatch_current_task() == current->render_task ?
            FM_FRAME_FROM_DRAW : FM_FRAME_FROM_TASK));
}

void FM_GLDisplay_presentRetained(struct FM_GLDisplay *display)
{
    if (!select_display(display)) return;
    if (!gl_visible || session_state != FM_GL_RUNNING || !backing_drawn || stats.flips ||
        stats.shows != 1) return;
    present_retained = 1;
    /* Then draw once after its flip: content that changed after the hidden
     * frame, with nothing left to request it, is drawn instead of left stale.
     * An unchanged view draws an empty frame. */
    run_next(FM_FrameSchedule_request(&current->schedule, FM_FRAME_FROM_TASK));
}

void FM_GLDisplay_deferFrame(struct FM_GLDisplay *display)
{
    if (!select_display(display)) return;
    draw_deferred = 1;
    requested = 1;
}

void FM_GLDisplay_skipFrame(struct FM_GLDisplay *display)
{
    if (!select_display(display)) return;
    draw_deferred = 1;
}

void FM_GLDisplay_restoreDrawTarget(struct FM_GLDisplay *display)
{
    if (!select_display(display)) return;
    gles_bind_framebuffer(GL_FRAMEBUFFER, gl.scale_framebuffer);
    gles_viewport(0, 0, (int)stats.render_width, (int)stats.render_height);
}

void FM_GLDisplay_setContinuous(struct FM_GLDisplay *display, int enabled)
{
    if (!select_display(display)) return;
    continuous = enabled != 0;
    if (continuous) FM_GLDisplay_requestFrame(display);
}

void FM_GLDisplay_setUncapped(struct FM_GLDisplay *display, int enabled)
{
    if (!select_display(display)) return;
    uncapped = enabled != 0;
}

const struct FM_GLStats *FM_GLDisplay_stats(const struct FM_GLDisplay *display)
{
    struct FM_GLDisplay *saved = current;
    const struct FM_GLStats *result;
    current = (struct FM_GLDisplay *)display;
    result = &stats;
    current = saved;
    return result;
}

void FM_GLDisplay_memory(const struct FM_GLDisplay *display,
                         struct FM_AllocatorStats *graphics_heap,
                         struct FM_AllocatorStats *native_memory)
{
    const struct FM_GLAllocators *allocators =
        display ? &display->session.config.allocators : 0;
    if (graphics_heap) {
        if (allocators && allocators->graphics_heap)
            FM_OffsetAllocator_stats(allocators->graphics_heap, graphics_heap);
        else *graphics_heap = (struct FM_AllocatorStats){0};
    }
    if (native_memory) {
        if (allocators && allocators->native_memory)
            FM_TLSF_stats(allocators->native_memory, native_memory);
        else *native_memory = (struct FM_AllocatorStats){0};
    }
}

struct FM_GLDisplay *FM_GLDisplay_presenting(void)
{
    return presenting;
}

unsigned int FM_GLDisplay_renderStackBytes(void)
{
    return GL_RENDER_STACK_SIZE;
}

