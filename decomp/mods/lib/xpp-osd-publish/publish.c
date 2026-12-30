#include "x70mod.h"
#include "xpp_osd_publish.h"
#include "publish_internal.h"
#include "fm_xpp_graphics_lease.h"
#include <stdint.h>
#include <string.h>

#define XPP_OSD_MODE_REC 3u
#define XPP_OSD_MODE_SETUP_REC 5u
#define FM_OSD_POOL_HEADROOM (512u * 1024u)

struct xpp_osd_publish_rect { unsigned int left, top, right, bottom; };
static unsigned char *FM_staging;
#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
/* The producer owns the attached window; LCD coordinates. */
static struct xpp_osd_publish_rect FM_staging_rect;
#ifdef XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA
static int FM_staging_opaque;
/* The same VGLIB task immediately configures this buffer after painting. */
static unsigned int FM_replaced_buffer;
#endif
#else
static unsigned int FM_staging_epoch;
#endif
static struct xpp_osd_publish_rect xpp_osd_publish_bounds;
static unsigned int xpp_osd_publish_lock;
static unsigned int xpp_osd_publish_writer_open;
static unsigned int xpp_osd_publish_next_sequence;
static unsigned int xpp_osd_publish_redraw_pending;

extern volatile unsigned char ui_mode;

volatile unsigned int xpp_osd_publish_active_record;
volatile unsigned int xpp_osd_publish_published_record;
volatile unsigned int xpp_osd_publish_copied_record;
volatile unsigned int xpp_osd_publish_copied_buffer_record;
volatile unsigned int xpp_osd_publish_copy_count_record;
volatile unsigned int xpp_osd_publish_output_calls_record;
static xpp_osd_publish_output_observer xpp_osd_publish_observer;
/* Last REC/SETUP_REC output: destination argument and skip reason
 * (0 copied, 1 inactive, 2 no destination, 3 contended, 4 no frame). */
volatile unsigned int xpp_osd_publish_last_destination_record;
volatile unsigned int xpp_osd_publish_last_skip_record;
volatile unsigned int xpp_osd_publish_skip_counts_record[5];
/* Redraw requests: posted, coalesced into a pending request, refused by mode. */
volatile unsigned int xpp_osd_publish_redraw_counts_record[3];

#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
static int FM_staging_live(void)
{
    return FM_staging != 0;
}
#else
/* The pool's low mapping is normal uncached. Both CPU users use that same
 * mapping under the frame lock. Only the stock destination goes to scanout. */
static int FM_staging_live(void)
{
    return FM_staging && FM_staging_epoch == FM_XppGraphics_poolEpoch();
}
#endif

static void xpp_osd_publish_barrier(void)
{
    __asm__ volatile("dmb sy" ::: "memory");
}

static int xpp_osd_publish_try_lock(void)
{
    unsigned int expected = 0;
    return __atomic_compare_exchange_n(&xpp_osd_publish_lock, &expected, 1, 0,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static int xpp_osd_publish_mode_supported(unsigned int mode)
{
    return mode == XPP_OSD_MODE_REC || mode == XPP_OSD_MODE_SETUP_REC;
}

static void xpp_osd_publish_unlock(void)
{
    xpp_osd_publish_barrier();
    __atomic_store_n(&xpp_osd_publish_lock, 0, __ATOMIC_RELEASE);
}

static int valid_rect(unsigned int x, unsigned int y,
                      unsigned int width, unsigned int height)
{
    return width && height && x < XPP_OSD_PUBLISH_WIDTH && y < XPP_OSD_PUBLISH_HEIGHT &&
        width <= XPP_OSD_PUBLISH_WIDTH - x && height <= XPP_OSD_PUBLISH_HEIGHT - y;
}

#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
int xpp_osd_publish_set_staging_rect(unsigned char *pixels, unsigned int x,
    unsigned int y, unsigned int width, unsigned int height,
    enum xpp_osd_publish_format format)
{
    if (pixels && !valid_rect(x, y, width, height)) return XPP_OSD_PUBLISH_ARGUMENT;
#ifdef XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA
    if (format != XPP_OSD_STRAIGHT_RGBA && format != XPP_OSD_OPAQUE_BGRA)
        return XPP_OSD_PUBLISH_ARGUMENT;
#else
    if (format != XPP_OSD_STRAIGHT_RGBA) return XPP_OSD_PUBLISH_ARGUMENT;
#endif
    if (!xpp_osd_publish_try_lock()) return XPP_OSD_PUBLISH_BUSY;
    if (xpp_osd_publish_is_active() || xpp_osd_publish_writer_open) {
        xpp_osd_publish_unlock();
        return XPP_OSD_PUBLISH_STATE;
    }
    FM_staging = pixels;
    FM_staging_rect = pixels ?
        (struct xpp_osd_publish_rect){x, y, x + width, y + height} :
        (struct xpp_osd_publish_rect){0};
#ifdef XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA
    FM_staging_opaque = pixels && format == XPP_OSD_OPAQUE_BGRA;
#endif
    __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELAXED);
    xpp_osd_publish_unlock();
    return XPP_OSD_PUBLISH_OK;
}

int xpp_osd_publish_set_staging(unsigned char *rgba)
{
    return xpp_osd_publish_set_staging_rect(rgba, 0, 0,
        XPP_OSD_PUBLISH_WIDTH, XPP_OSD_PUBLISH_HEIGHT, XPP_OSD_STRAIGHT_RGBA);
}
#endif

int xpp_osd_publish_begin(unsigned char **rgba)
{
    if (!rgba) return XPP_OSD_PUBLISH_ARGUMENT;
    if (!xpp_osd_publish_mode_supported(ui_mode)) return XPP_OSD_PUBLISH_MODE;
    if (!xpp_osd_publish_try_lock()) return XPP_OSD_PUBLISH_BUSY;
    if (xpp_osd_publish_writer_open) {
        xpp_osd_publish_unlock();
        return XPP_OSD_PUBLISH_STATE;
    }
#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
    if (!FM_staging_live()) {
        xpp_osd_publish_unlock();
        return XPP_OSD_PUBLISH_STATE;
    }
#else
    if (!FM_staging_live()) {
        __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELAXED);
        FM_staging_epoch = FM_XppGraphics_poolEpoch();
        FM_staging = FM_XppGraphics_reserveWithHeadroom(XPP_OSD_PUBLISH_FRAME_BYTES,
                                                       64u, FM_OSD_POOL_HEADROOM);
        if (!FM_staging_live()) {
            xpp_osd_publish_unlock();
            return XPP_OSD_PUBLISH_NO_STORAGE;
        }
    }
#endif
    xpp_osd_publish_writer_open = 1;
    *rgba = FM_staging;
    return XPP_OSD_PUBLISH_OK;
}

int xpp_osd_publish_commit_rect(unsigned int x, unsigned int y, unsigned int width,
                                unsigned int height)
{
    unsigned int sequence;
    if (!xpp_osd_publish_writer_open) return XPP_OSD_PUBLISH_STATE;
    if (!valid_rect(x, y, width, height)) return XPP_OSD_PUBLISH_ARGUMENT;
#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
    if (x < FM_staging_rect.left || y < FM_staging_rect.top ||
        x + width > FM_staging_rect.right || y + height > FM_staging_rect.bottom)
        return XPP_OSD_PUBLISH_ARGUMENT;
#endif
    if (!FM_staging_live() || !xpp_osd_publish_mode_supported(ui_mode)) {
        (void)xpp_osd_publish_cancel();
        return XPP_OSD_PUBLISH_MODE;
    }
    xpp_osd_publish_bounds = (struct xpp_osd_publish_rect){x, y, x + width, y + height};
    sequence = ++xpp_osd_publish_next_sequence;
    if (!sequence) sequence = ++xpp_osd_publish_next_sequence;
    /* The consumer takes this same lock, then reads the sequence and pixels. */
    xpp_osd_publish_barrier();
    __atomic_store_n(&xpp_osd_publish_published_record, sequence, __ATOMIC_RELEASE);
    xpp_osd_publish_writer_open = 0;
    xpp_osd_publish_unlock();
    return XPP_OSD_PUBLISH_OK;
}

int xpp_osd_publish_commit(void)
{
    return xpp_osd_publish_commit_rect(0, 0, XPP_OSD_PUBLISH_WIDTH, XPP_OSD_PUBLISH_HEIGHT);
}

int xpp_osd_publish_cancel(void)
{
    if (!xpp_osd_publish_writer_open) return XPP_OSD_PUBLISH_STATE;
    /* A partial write may have overwritten the old staging image. */
    __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELAXED);
    xpp_osd_publish_barrier();
    xpp_osd_publish_writer_open = 0;
    xpp_osd_publish_unlock();
    return XPP_OSD_PUBLISH_OK;
}

int xpp_osd_publish_request_redraw(void)
{
    unsigned int expected = 0;
    if (!xpp_osd_publish_mode_supported((unsigned int)ui_mode)) {
        ++xpp_osd_publish_redraw_counts_record[2];
        return XPP_OSD_PUBLISH_MODE;
    }
    if (!__atomic_compare_exchange_n(&xpp_osd_publish_redraw_pending, &expected, 1,
                                     0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        ++xpp_osd_publish_redraw_counts_record[1];
        return XPP_OSD_PUBLISH_COALESCED;
    }
    ++xpp_osd_publish_redraw_counts_record[0];
    xpp_osd_publish_target_request_redraw();
    return XPP_OSD_PUBLISH_OK;
}

void xpp_osd_publish_redraw_complete(void)
{
    __atomic_store_n(&xpp_osd_publish_redraw_pending, 0, __ATOMIC_RELEASE);
}

void xpp_osd_publish_set_active(unsigned int active)
{
    __atomic_store_n(&xpp_osd_publish_active_record, active != 0, __ATOMIC_RELEASE);
}

unsigned int xpp_osd_publish_is_active(void)
{
    return __atomic_load_n(&xpp_osd_publish_active_record, __ATOMIC_ACQUIRE);
}

int FM_XppOsd_retire(void)
{
    if (!xpp_osd_publish_try_lock()) return XPP_OSD_PUBLISH_BUSY;
    __atomic_store_n(&xpp_osd_publish_published_record, 0, __ATOMIC_RELAXED);
#ifndef XPP_OSD_PUBLISH_EXTERNAL_STAGING
    /* External staging stays attached: its producer owns and detaches it. */
    if (FM_staging_live() && FM_XppGraphics_releaseScanout(FM_staging, FM_staging_epoch)) {
        xpp_osd_publish_unlock();
        return XPP_OSD_PUBLISH_BUSY;
    }
    FM_staging = 0;
#endif
    xpp_osd_publish_unlock();
    return XPP_OSD_PUBLISH_OK;
}

unsigned int xpp_osd_publish_published_sequence(void)
{
    return __atomic_load_n(&xpp_osd_publish_published_record, __ATOMIC_ACQUIRE);
}

unsigned int xpp_osd_publish_copied_sequence(void)
{
    return __atomic_load_n(&xpp_osd_publish_copied_record, __ATOMIC_ACQUIRE);
}

void xpp_osd_publish_set_output_observer(xpp_osd_publish_output_observer observer)
{
    __atomic_store_n(&xpp_osd_publish_observer, observer, __ATOMIC_RELEASE);
}

void xpp_osd_publish_output_observed(unsigned int mode)
{
    xpp_osd_publish_output_observer observer;
    if (!xpp_osd_publish_mode_supported(mode)) return;
    observer = __atomic_load_n(&xpp_osd_publish_observer, __ATOMIC_ACQUIRE);
    if (observer) observer(mode, xpp_osd_publish_copied_sequence(),
        __atomic_load_n(&xpp_osd_publish_output_calls_record, __ATOMIC_RELAXED),
        __atomic_load_n(&xpp_osd_publish_copy_count_record, __ATOMIC_RELAXED));
}

#ifndef XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA
static unsigned char xpp_osd_publish_over(unsigned int source, unsigned int destination,
    unsigned int source_weight, unsigned int destination_weight, unsigned int weight)
{
    return (unsigned char)((source * source_weight + destination * destination_weight
        + weight / 2u) / weight);
}
#endif

/* destination is the window's top-left pixel; only the committed bounds are composed. */
static void xpp_osd_publish_composite(unsigned char *destination, unsigned int stride)
{
    const struct xpp_osd_publish_rect bounds = xpp_osd_publish_bounds;
#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
    const struct xpp_osd_publish_rect stage = FM_staging_rect;
    const unsigned int source_width = stage.right - stage.left;
#endif
    const unsigned int left = bounds.left;
    for (unsigned int y = bounds.top; y < bounds.bottom; ++y) {
#ifdef XPP_OSD_PUBLISH_EXTERNAL_STAGING
        const unsigned char *source = FM_staging +
            ((y - stage.top) * source_width + left - stage.left) * XPP_OSD_PUBLISH_PIXEL_BYTES;
#else
        const unsigned char *source = FM_staging + y * XPP_OSD_PUBLISH_STRIDE +
            left * XPP_OSD_PUBLISH_PIXEL_BYTES;
#endif
        unsigned char *pixel = destination + y * stride + left * XPP_OSD_PUBLISH_PIXEL_BYTES;
#if defined(XPP_OSD_PUBLISH_EXTERNAL_STAGING) && defined(XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA)
        if (FM_staging_opaque) {
            memcpy(pixel, source, (bounds.right - left) * XPP_OSD_PUBLISH_PIXEL_BYTES);
            continue;
        }
#endif
        for (unsigned int x = left; x < bounds.right; ++x, source += 4, pixel += 4) {
            unsigned int alpha = source[3];
            if (!alpha) continue;
#ifdef XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA
            if (alpha == 255u) {
                pixel[0] = source[2];
                pixel[1] = source[1];
                pixel[2] = source[0];
                pixel[3] = 255u;
            } else {
                const unsigned int inverse = 255u - alpha;
                for (unsigned int channel = 0; channel < 3; ++channel)
                    pixel[channel] = (unsigned char)((source[2 - channel] * alpha
                        + pixel[channel] * inverse + 127u) / 255u);
                pixel[3] = (unsigned char)(alpha + (pixel[3] * inverse + 127u) / 255u);
            }
#else
            if (alpha == 255u) {
                pixel[0] = 255u;
                pixel[1] = source[2];
                pixel[2] = source[1];
                pixel[3] = source[0];
            } else {
                const unsigned int source_weight = alpha * 255u;
                const unsigned int destination_weight = pixel[0] * (255u - alpha);
                const unsigned int weight = source_weight + destination_weight;
                /* The staging image is straight RGBA. The stock window holds
                 * straight A,B,G,R, so combine weighted colors and store the
                 * resulting straight channels with the combined alpha. */
                for (unsigned int channel = 0; channel < 3; ++channel) {
                    pixel[1 + channel] = xpp_osd_publish_over(source[2 - channel],
                        pixel[1 + channel], source_weight, destination_weight, weight);
                }
                pixel[0] = (unsigned char)((weight + 127u) / 255u);
            }
#endif
        }
    }
}

static int xpp_osd_publish_copy_output(unsigned int mode, unsigned int destination,
    unsigned int output_key, uint16_t width, uint16_t height, int replace)
{
    const unsigned int stride = width * XPP_OSD_PUBLISH_PIXEL_BYTES;
    unsigned int sequence, count, generation;
    if (!xpp_osd_publish_mode_supported(mode)) return 0;
    generation = xpp_osd_publish_output_handoff_observe(mode, output_key);
    __atomic_store_n(&xpp_osd_publish_output_calls_record,
                     __atomic_load_n(&xpp_osd_publish_output_calls_record, __ATOMIC_RELAXED) + 1u,
                     __ATOMIC_RELAXED);
    xpp_osd_publish_last_destination_record = destination;
    xpp_osd_publish_last_skip_record = 1;
    if (!xpp_osd_publish_is_active()) { ++xpp_osd_publish_skip_counts_record[1]; return 0; }
    xpp_osd_publish_last_skip_record = 2;
    if (!destination || output_key > 1u || width < XPP_OSD_PUBLISH_WIDTH ||
        height < XPP_OSD_PUBLISH_HEIGHT || height > (UINT32_MAX - destination) / stride) {
        ++xpp_osd_publish_skip_counts_record[2];
        return 0;
    }
    /* Never wait on a preempted producer. A contended frame is skipped and
     * stock continues untouched; the next output call can retry it. */
    xpp_osd_publish_last_skip_record = 3;
    if (!xpp_osd_publish_try_lock()) { ++xpp_osd_publish_skip_counts_record[3]; return 0; }
    sequence = xpp_osd_publish_published_sequence();
    xpp_osd_publish_last_skip_record = 4;
    if (!sequence || !xpp_osd_publish_is_active() || !FM_staging_live()) {
        ++xpp_osd_publish_skip_counts_record[4];
        xpp_osd_publish_unlock();
        return 0;
    }
#if defined(XPP_OSD_PUBLISH_EXTERNAL_STAGING) && defined(XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA)
    if (replace) {
        if (!FM_staging_opaque) {
            xpp_osd_publish_unlock();
            return 0;
        }
        memset((void *)(uintptr_t)destination, 0, (size_t)height * stride);
    }
#else
    (void)replace;
#endif
    xpp_osd_publish_last_skip_record = 0;
    ++xpp_osd_publish_skip_counts_record[0];
    const unsigned int origin = ((height - XPP_OSD_PUBLISH_HEIGHT) / 2u) * stride +
        ((width - XPP_OSD_PUBLISH_WIDTH) / 2u) * XPP_OSD_PUBLISH_PIXEL_BYTES;
    xpp_osd_publish_composite((unsigned char *)(uintptr_t)(destination + origin), stride);
    xpp_osd_publish_barrier();
    xpp_osd_publish_output_handoff_on_copy(mode, sequence, output_key,
                                           generation);
    __atomic_store_n(&xpp_osd_publish_copied_buffer_record, destination, __ATOMIC_RELAXED);
    count = __atomic_load_n(&xpp_osd_publish_copy_count_record, __ATOMIC_RELAXED) + 1u;
    __atomic_store_n(&xpp_osd_publish_copy_count_record, count, __ATOMIC_RELAXED);
    __atomic_store_n(&xpp_osd_publish_copied_record, sequence, __ATOMIC_RELEASE);
    xpp_osd_publish_unlock();
    return 1;
}

int xpp_osd_publish_on_stock_output(unsigned int mode, unsigned int destination,
                                    unsigned int output_key, uint16_t width, uint16_t height)
{
#if defined(XPP_OSD_PUBLISH_EXTERNAL_STAGING) && defined(XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA)
    const unsigned int replaced = FM_replaced_buffer;
    FM_replaced_buffer = 0;
    if (replaced && destination == replaced && output_key == 1u) return 1;
#endif
    return xpp_osd_publish_copy_output(mode, destination, output_key, width, height, 0);
}

#if defined(XPP_OSD_PUBLISH_EXTERNAL_STAGING) && defined(XPP_OSD_PUBLISH_PREMULTIPLIED_BGRA)
/* The single-layer paint call's buffer is the full LCD window. */
int xpp_osd_publish_replace_lcd_paint(unsigned int destination)
{
    FM_replaced_buffer = 0;
    if (!xpp_osd_publish_copy_output(XPP_OSD_MODE_REC, destination, 1u,
                                     XPP_OSD_PUBLISH_WIDTH, XPP_OSD_PUBLISH_HEIGHT, 1)) return 0;
    FM_replaced_buffer = destination;
    return 1;
}
#endif
