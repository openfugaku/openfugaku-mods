/* XPP (X-T20) recipe QR scan backend (qr_scan_xpp.h).
 *
 * Frame source: the observer role of lib/live-view-handoff runs after the
 * presenter and before the painter on each completed live-view frame, in
 * interrupt context. It only reads the stock frame: state word checks, a
 * cache clean+invalidate of the rows it is about to read, and one extension
 * copyFrame call through a try-CAS busy word when the scanner has asked
 * for a frame (at most one copy per SCAN_INTERVAL_MS, the X70 scanner's
 * interval). No NEON/VFP registers (general-regs-only), no allocation,
 * locks, card I/O or frame writes.
 *
 * Decoding runs outside the interrupt: a worker task claims the copied
 * frame under the same busy word, runs the extension detector and its
 * payload check, and keeps the raw URL text for poll. A supervisor timer
 * (timer task, 20 ms, only while arming/arm requests are live) acquires
 * and releases the extension, starts and stops the worker, recreates the
 * scanner when the live-view layout changes, and runs the host probe
 * requests. Accepted frames are the LCD and EVF
 * layouts FM_XppLiveView_picture reads, cropped ones included. The scanner holds
 * a full-resolution center crop (at most 480x480) of the frame luma: at
 * 2x2 decimation a full-length share URL's modules alias (measured on
 * the emulator: decimated copies found candidates but never decoded a
 * 578-char URL, while a full-resolution crop reads it). The decimated
 * mode remains selectable through the probe (`decimate_mode`) for cost
 * comparison; the extension copyFrame decimates when asked (scan.c).
 *
 * The crop's pixels (460,800 bytes at 480x480) lie in the still effects' REC
 * scratch (lib/still-passes, one owner at a time), held from the scanner's
 * creation to its destruction: the C heap has no such block while a menu is
 * open. A card without the still chain, or a chain that keeps its scratch
 * longer than ARENA_WAIT_TICKS, leaves the heap and then the decimated copy. */

#pragma GCC target("general-regs-only")   /* observer: interrupt context, no NEON/VFP */
#include <string.h>

#include "qr_scan_xpp.h"
#include "../scan.h"
#include "../../recipe-qr-export/share.h"
#include "fm_extension.h"
#include "fm_stack_budget.h"
#include "fm_tasks.h"
#include "x70_lifetime.h"
#include "xpp_stock_entry.h"
#include "x70mod.h"
#include "xpp_live_view_handoff.h"

extern volatile unsigned int kernel_tick_count;    /* 10 ms ticks; target symbol evidence */

/* lib/still-passes (xpp_still_arena.h); absent on a card without still effects. */
extern unsigned char *FM_XppStillArena_lend(unsigned int bytes) __attribute__((weak));
extern int FM_XppStillArena_recalled(void) __attribute__((weak));
extern void FM_XppStillArena_release(unsigned char *arena, unsigned int converting_raw)
    __attribute__((weak));
/* 0 when the range is mapped as normal read/write memory (chain.c). */
extern int xpp_still_mapped_rw(unsigned int address, unsigned int bytes) __attribute__((weak));

#define WORKER_STACK_BYTES 8192 /* as the X70 scanner worker */
FM_STACK_TASK(worker_entry, WORKER_STACK_BYTES);

enum {
    SCAN_INTERVAL_TICKS = 20,       /* 200 ms at the 10 ms kernel tick */
    SUPERVISOR_MS = 20,
    WORKER_PARK_MS = 10,
    CROP_MAX = 480,
    ARENA_WAIT_TICKS = 200,         /* 2 s: a photo's effects may still hold the scratch */
    LINE_BYTES = 64,
};

#define LOADER_ID FM_EXTENSION_RECIPE_QR_IMPORT

static void supervisor_tick(void);
static void worker_entry(void *unused);

X70_SHARED volatile struct FM_RecipeQrScanProbe FM_RecipeQrScan_probe;

static struct {
    volatile unsigned int want_armed;
    volatile unsigned int busy;         /* one scanner user at a time (CAS) */
    volatile unsigned int have_frame;
    volatile unsigned int last_copy_tick;
    volatile unsigned int last_layout;  /* active_w | active_h << 16, observer-seen */
    volatile unsigned int last_buf;     /* buf_w | buf_h << 16, observer-seen */
    unsigned int scan_layout;           /* active layout the scanner matches */
    unsigned int scan_buf;              /* backing buffer size the scanner matches */
    unsigned int scan_key;              /* scan_layout/scan_buf/decimate key */
    unsigned int scan_width, scan_height;
    unsigned int scan_decimate;
    volatile unsigned int scan_alloc_failed;
    unsigned int start_frames, start_refused, start_copies;
    struct FM_RecipeQrScan *scan;
    unsigned char *arena;               /* the scan's pixels in the still scratch, or 0 */
    unsigned int arena_waiting, arena_since;
    const struct FM_RecipeQrImport *decoder;
    FM_TaskId worker_task;
    void *worker_stack;
    unsigned int acquired;
    unsigned int nopack_tried;
    volatile unsigned int supervisor_started;
    struct x70_timer supervisor_timer;
    unsigned int worker_stack_bytes;
    char result_url[FM_QR_SCAN_URL_CAPACITY];
    int result_length;
    volatile unsigned int result_ready;
    struct FM_RecipeQrScanArea area;    /* of the last copied frame; written under the busy word */
    volatile unsigned int area_valid;
} qr;

static unsigned int now(void)
{
    return kernel_tick_count;
}

static int cas(volatile unsigned int *word, unsigned int from, unsigned int to)
{
    return __sync_bool_compare_and_swap(word, from, to);
}

/* Cache-line clean+invalidate (DCCIMVAC) over [address, address+bytes): the
 * frame DMA wrote these lines behind the CPU's back. Clean as well, so a line
 * the presenter or painter left dirty (the crop edges share lines with
 * pixels outside it) is written back, never discarded. */
static void invalidate(unsigned int address, unsigned int bytes)
{
    unsigned int a = address & ~(LINE_BYTES - 1u), end = address + bytes, i;
    for (i = a; i + LINE_BYTES <= end; i += LINE_BYTES)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(i) : "memory");
    if (i < end)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" ::"r"(i) : "memory");
    __asm__ volatile("dsb" ::: "memory");
}

/* The picture's place in the slot, with an even number of rows for the 2x2 decimation. */
struct qr_frame {
    unsigned int buf_w, buf_h;
    unsigned int col0, row0;
    unsigned int active_w, active_h;
};

static unsigned int accepted(const struct FM_XppLiveViewFrame *d, struct qr_frame *f)
{
    struct FM_XppLiveViewPicture p;
    if (!FM_XppLiveView_picture(d, &p) || p.bottom < p.top + 16u || p.right < p.left + 16u) return 0;
    f->buf_w = p.slot_width;
    f->buf_h = p.slot_rows;
    f->col0 = p.left;
    f->row0 = p.top;
    f->active_w = p.right - p.left;
    f->active_h = (p.bottom - p.top) & ~1u;
    return f->active_w | f->active_h << 16;
}

/* 0 when the supervisor runs. A refused timer clears the flag, so the next
 * poll or request tries again. */
static int start_supervisor(void)
{
    int status;
    if (!cas(&qr.supervisor_started, 0, 1)) return 0;
    status = x70_timer_start(&qr.supervisor_timer, X70_TIMER_PERIODIC,
                             SUPERVISOR_MS, supervisor_tick);
    if (status) __atomic_store_n(&qr.supervisor_started, 0, __ATOMIC_RELEASE);
    return status;
}

/* The decimated scanner reads the whole slot: its area is the picture in it. */
static void set_area(const struct qr_frame *f, unsigned int x0, unsigned int y0)
{
    /* Word by word: no library copy in interrupt context. */
    qr.area.slot_width = f->buf_w;
    qr.area.slot_rows = f->buf_h;
    qr.area.x = qr.scan_decimate ? f->col0 : x0;
    qr.area.y = qr.scan_decimate ? f->row0 : y0;
    qr.area.width = FM_RecipeQrScan_probe.area_width = qr.scan_decimate ? f->active_w : qr.scan_width;
    qr.area.height = FM_RecipeQrScan_probe.area_height = qr.scan_decimate ? f->active_h : qr.scan_height;
    __atomic_store_n(&qr.area_valid, 1, __ATOMIC_RELEASE);
}

/* The interrupt-context observer. Fast paths read only state words. */
void FM_RecipeQrScan_observed(const struct FM_XppLiveViewObserved *event)
{
    unsigned int *args = event->args;
    int presented = event->presented;
    struct qr_frame f = {0};
    unsigned int layout, buf, t, i, stride;

    (void)presented;    /* a presented frame is a complete copy; reading it is safe */
    if (!qr.want_armed && !FM_RecipeQrScan_probe.request)
        return;
    if (FM_RecipeQrScan_probe.request && !qr.supervisor_started)
        (void)start_supervisor();
    if (!qr.want_armed)
        return;

    layout = accepted((const struct FM_XppLiveViewFrame *)args[1], &f);
    FM_RecipeQrScan_probe.frames_seen++;
    if (!layout) {
        FM_RecipeQrScan_probe.layout_refused++;
        return;
    }
    buf = f.buf_w | f.buf_h << 16;
    FM_RecipeQrScan_probe.last_width = f.active_w;
    FM_RecipeQrScan_probe.last_rows = f.active_h;
    __atomic_store_n(&qr.last_buf, buf, __ATOMIC_RELEASE);
    __atomic_store_n(&qr.last_layout, layout, __ATOMIC_RELEASE);
    if (!qr.scan || qr.scan_layout != layout || qr.scan_buf != buf)
        return;                     /* the supervisor (re)creates the scanner */
    if (qr.have_frame)
        return;                     /* still unconsumed: one frame at a time */
    if (!cas(&qr.busy, 0, 1)) {
        FM_RecipeQrScan_probe.copy_refused++;
        return;
    }
    t = now();
    if (qr.have_frame || qr.scan_layout != layout || qr.scan_buf != buf ||
        (qr.last_copy_tick && (int)(t - qr.last_copy_tick) < SCAN_INTERVAL_TICKS) ||
        !qr.decoder || !qr.decoder->copyFrame) {
        qr.busy = 0;
        return;
    }
    stride = f.buf_w * 2u;
    {
        unsigned int base = ((const struct FM_XppLiveViewFrame *)args[1])->address;
        unsigned int x0 = qr.scan_decimate ? 0 : f.col0 + (((f.active_w - qr.scan_width) / 2u) & ~1u);
        unsigned int y0 = qr.scan_decimate ? 0 : f.row0 + (f.active_h - qr.scan_height) / 2u;
        unsigned int last = qr.scan_decimate ? qr.scan_height * 2u : y0 + qr.scan_height;
        /* Guard against scan.c's stride == scan_width * 4 decimate trigger. */
        if (qr.scan_decimate ? (stride != qr.scan_width * 4u || last > f.buf_h)
                             : (stride == qr.scan_width * 4u || x0 + qr.scan_width > f.buf_w ||
                                last > f.buf_h)) {
            FM_RecipeQrScan_probe.copy_refused++;
            __atomic_store_n(&qr.busy, 0, __ATOMIC_RELEASE);
            return;
        }
        /* Invalidate exactly the source rows copyFrame will read. */
        for (i = y0; i < last; i += qr.scan_decimate ? 2u : 1u)
            invalidate(base + i * stride + x0 * 2u,
                       qr.scan_decimate ? stride : qr.scan_width * 2u);
        if (qr.decoder->copyFrame(qr.scan,
                                  (const uint8_t *)(uintptr_t)(base + y0 * stride + x0 * 2u),
                                  stride)) {
            __asm__ volatile("dmb ish" ::: "memory");
            qr.last_copy_tick = t;
            qr.have_frame = 1;
            set_area(&f, x0, y0);
            FM_RecipeQrScan_probe.copies++;
        } else {
            FM_RecipeQrScan_probe.copy_refused++;
        }
    }
    __atomic_store_n(&qr.busy, 0, __ATOMIC_RELEASE);
}
FM_ON(FM_XppLiveViewObserved, FM_RecipeQrScan_observed);

static int url_prefix_ok(const uint8_t *url, int length)
{
    static const char settings_prefix[] = "https://fujimod.com/settings#?v1=";
    static const char bundle_prefix[] = "https://fujimod.com/bundle#?v1=";
    unsigned int recipe_len = (unsigned int)(sizeof(FM_RECIPE_QR_URL_PREFIX) - 1);
    unsigned int settings_len = (unsigned int)(sizeof(settings_prefix) - 1);
    unsigned int bundle_len = (unsigned int)(sizeof(bundle_prefix) - 1);

    if (length > (int)recipe_len && !memcmp(url, FM_RECIPE_QR_URL_PREFIX, recipe_len))
        return 1;
    if (length > (int)settings_len && !memcmp(url, settings_prefix, settings_len))
        return 1;
    if (length > (int)bundle_len && !memcmp(url, bundle_prefix, bundle_len))
        return 1;
    return 0;
}

/* One detection pass over the claimed frame, busy word held. */
static void scan_frame(void)
{
    unsigned int started = now(), candidates, i;
    int found = 0;

    candidates = (unsigned int)qr.decoder->detect(qr.scan);
    FM_RecipeQrScan_probe.detections++;
    FM_RecipeQrScan_probe.candidates = candidates;
    for (i = 0; i < candidates && qr.want_armed && !found; ++i) {
        struct FM_QrResult result;
        const char *json = qr.decoder->read(qr.scan, (int)i, &result);
        int raw_length = -1;
        const uint8_t *raw;
        if (!json) {
            FM_RecipeQrScan_probe.read_fail++;
            continue;
        }
        if (!qr.decoder->readRaw) {
            FM_RecipeQrScan_probe.raw_fail++;
            continue;
        }
        raw = qr.decoder->readRaw(qr.scan, (int)i, &raw_length);
        if (!raw || raw_length <= 0 || raw_length >= (int)sizeof(qr.result_url) ||
            !url_prefix_ok(raw, raw_length)) {
            FM_RecipeQrScan_probe.raw_fail++;
            continue;
        }
        memcpy(qr.result_url, raw, (size_t)raw_length);
        qr.result_url[raw_length] = 0;
        qr.result_length = raw_length;
        __atomic_store_n(&qr.result_ready, 1, __ATOMIC_RELEASE);
        FM_RecipeQrScan_probe.result_ready = 1;
        FM_RecipeQrScan_probe.result_length = raw_length;
        FM_RecipeQrScan_probe.results++;
        found = 1;
    }
    FM_RecipeQrScan_probe.detect_ticks_last = now() - started;
    if (FM_RecipeQrScan_probe.detect_ticks_last > FM_RecipeQrScan_probe.detect_ticks_max)
        FM_RecipeQrScan_probe.detect_ticks_max = FM_RecipeQrScan_probe.detect_ticks_last;
}

/* A photo waits for the scratch: scan nothing more and give it back. */
static int photo_waits(void)
{
    return qr.arena && FM_XppStillArena_recalled();
}

static void worker_entry(void *unused)
{
    (void)unused;
    for (;;) {
        if (!FM_Tasks_park(qr.worker_task, WORKER_PARK_MS))
            return;
        if (!qr.want_armed || !qr.have_frame || !qr.scan || photo_waits())
            continue;
        if (!cas(&qr.busy, 0, 1))
            continue;
        if (qr.want_armed && qr.have_frame && qr.scan && qr.decoder) {
            qr.have_frame = 0;
            scan_frame();
        }
        __atomic_store_n(&qr.busy, 0, __ATOMIC_RELEASE);
    }
}
XPP_STOCK_CALLBACK(worker_entry);

static void update_probe_state(void)
{
    FM_RecipeQrScan_probe.armed = qr.want_armed && qr.scan ? 1 : 0;
    FM_RecipeQrScan_probe.want_armed = qr.want_armed;
    FM_RecipeQrScan_probe.worker_active = qr.worker_task ? 1 : 0;
    FM_RecipeQrScan_probe.scan_width = qr.scan ? qr.scan_width : 0;
    FM_RecipeQrScan_probe.scan_height = qr.scan ? qr.scan_height : 0;
    FM_RecipeQrScan_probe.held_bytes =
        qr.worker_stack_bytes + (qr.scan ? (qr.arena ? 0u : (unsigned int)FM_RECIPE_QR_PIXEL_BYTES(qr.scan_width, qr.scan_height)) + 4096u : 0u);
}

/* Free the scanner, then the scratch its pixels were in. Busy word held. */
static void destroy_scan(void)
{
    if (qr.scan)
        qr.decoder->destroy(qr.scan);
    qr.scan = 0;
    if (qr.arena)
        FM_XppStillArena_release(qr.arena, 0);
    qr.arena = 0;
    FM_RecipeQrScan_probe.arena_bytes = 0;
}

/* The still scratch for a crop. 1: qr.arena is set, or it is not to be had
 * and the heap is next. 0: its owner may return it soon, try again. */
static int reserve_arena(unsigned int bytes)
{
    if (!FM_XppStillArena_lend || !FM_XppStillArena_recalled || !FM_XppStillArena_release ||
        !xpp_still_mapped_rw)
        return 1;
    qr.arena = FM_XppStillArena_lend(bytes);
    /* As the still chain does: stock can remap the range in another mode. */
    if (qr.arena && xpp_still_mapped_rw((unsigned int)(uintptr_t)qr.arena, bytes)) {
        FM_XppStillArena_release(qr.arena, 0);
        qr.arena = 0;
    }
    if (qr.arena) {
        FM_RecipeQrScan_probe.arena_bytes = bytes;
    } else {
        if (!qr.arena_waiting) {
            qr.arena_waiting = 1;
            qr.arena_since = now();
        }
        if (now() - qr.arena_since < ARENA_WAIT_TICKS)
            return 0;
    }
    qr.arena_waiting = 0;
    return 1;
}

/* Acquire the extension (and, on an image-mode test card with no v2
 * runtime to name the pack, the seeded pack path) and start the worker
 * and scanner. Timer task context; retries every tick. */
static int arm_step(void)
{
    FM_ExtensionState state;
    unsigned int status, layout;

    if (!qr.acquired) {
        if (FM_Extension_acquire(LOADER_ID) != 0)
            return 0;
        qr.acquired = 1;
    }
    state = FM_extensionState();
    status = state.status[LOADER_ID];
    FM_RecipeQrScan_probe.extension_status = status;
    FM_RecipeQrScan_probe.extension_error = state.error[LOADER_ID];
    if (status == FM_EXTENSION_FAILED &&
        state.error[LOADER_ID] == FM_EXTENSION_ERROR_NO_PACK && !qr.nopack_tried) {
        /* No runtime published a pack path (image-mode card): fall back to
         * the pack seeded at the default library path, once. */
        qr.nopack_tried = 1;
        (void)FM_Extension_setDefaultPack("/lib/EXTENSIO.BIN");
        return 0;
    }
    if (status != FM_EXTENSION_LOADED)
        return 0;
    if (!qr.decoder) {
        qr.decoder = (const struct FM_RecipeQrImport *)FM_Extension_exports(LOADER_ID);
        if (!qr.decoder)
            return 0;
    }
    if (!qr.worker_task) {
        unsigned char *stack = x70_malloc(WORKER_STACK_BYTES + 8u);
        const struct FM_TaskConfig config = {
            .channel = 0, .priority = 12, .stack_bytes = WORKER_STACK_BYTES,
            .entry = worker_entry, .context = 0,
            .stack = stack ? (void *)(((uintptr_t)stack + 7u) & ~(uintptr_t)7u) : 0,
            .name = "qr scan", .cores = 1,
        };
        if (!stack) {
            qr.scan_alloc_failed = 1;
            return 0;
        }
        qr.worker_stack = stack;
        qr.worker_stack_bytes = WORKER_STACK_BYTES + 8u;
        if (!FM_Tasks_start(&config, &qr.worker_task)) {
            x70_free(stack);
            qr.worker_stack = 0;
            qr.worker_stack_bytes = 0;
            qr.scan_alloc_failed = 1;
            return 0;
        }
    }
    layout = __atomic_load_n(&qr.last_layout, __ATOMIC_ACQUIRE);
    if (layout) {
        unsigned int buf = __atomic_load_n(&qr.last_buf, __ATOMIC_ACQUIRE);
        unsigned int buf_w = buf & 0xffffu, buf_h = buf >> 16;
        unsigned int decimate = FM_RecipeQrScan_probe.decimate_mode ? 1 : 0;
        unsigned int key = layout ^ (buf * 2654435761u) ^ (decimate ? 0x40000000u : 0);
        unsigned int sw, sh;
        if (!buf_w || !buf_h)
            return 0;
        if (decimate) {
            sw = buf_w / 2u, sh = buf_h / 2u;
        } else {
            sw = ((layout & 0xffffu) < CROP_MAX ? layout & 0xffffu : CROP_MAX) & ~1u;
            sh = ((layout >> 16) < CROP_MAX ? layout >> 16 : CROP_MAX) & ~1u;
            /* Avoid scan.c's stride == scan_width * 4 decimate path. */
            if (sw * 2u == buf_w && sw > 16u)
                sw -= 2u;
        }
        if (qr.scan_key != key || qr.scan_layout != layout || qr.scan_buf != buf) {
            if (!cas(&qr.busy, 0, 1))
                return 0;
            destroy_scan();
            if (!decimate && !reserve_arena(FM_RECIPE_QR_PIXEL_BYTES(sw, sh))) {
                qr.scan_layout = qr.scan_buf = qr.scan_key = 0;
                qr.have_frame = 0;
                __atomic_store_n(&qr.busy, 0, __ATOMIC_RELEASE);
                return 0;
            }
            qr.scan = qr.decoder->create((int)sw, (int)sh, qr.arena);
            if (!qr.scan)
                destroy_scan();
            if (!qr.scan && !decimate) {
                /* No scratch, and the heap has no block for the crop while a
                 * menu is open. The decimated copy reads short codes only. */
                decimate = 1;
                sw = buf_w / 2u, sh = buf_h / 2u;
                qr.scan = qr.decoder->create((int)sw, (int)sh, 0);
                if (qr.scan)
                    FM_RecipeQrScan_probe.crop_fallbacks++;
            }
            qr.scan_layout = qr.scan ? layout : 0;
            qr.scan_buf = qr.scan ? buf : 0;
            qr.scan_key = qr.scan ? key : 0;
            qr.scan_width = qr.scan ? sw : 0;
            qr.scan_height = qr.scan ? sh : 0;
            qr.scan_decimate = qr.scan ? decimate : 0;
            qr.scan_alloc_failed = qr.scan ? 0 : 1;
            qr.have_frame = 0;
            __atomic_store_n(&qr.busy, 0, __ATOMIC_RELEASE);
        }
    }
    return 0;
}

/* Free the scanner and its scratch; 0: a scan is running, try again. */
static int return_scratch(void)
{
    if (!cas(&qr.busy, 0, 1))
        return 0;
    destroy_scan();
    qr.scan_layout = 0;
    qr.scan_buf = 0;
    qr.scan_key = 0;
    qr.scan_width = qr.scan_height = 0;
    qr.have_frame = 0;
    __atomic_store_n(&qr.busy, 0, __ATOMIC_RELEASE);
    return 1;
}

/* Release worker, scanner and extension. Timer task context; steps retry
 * every tick until done, then the supervisor timer stops. */
static int disarm_step(void)
{
    if (qr.worker_task) {
        if (!FM_Tasks_stop(qr.worker_task))
            return 0;
        qr.worker_task = 0;
        if (qr.worker_stack) {
            x70_free(qr.worker_stack);
            qr.worker_stack = 0;
            qr.worker_stack_bytes = 0;
        }
    }
    if (qr.scan && !return_scratch())
        return 0;
    qr.last_layout = 0;
    qr.last_buf = 0;
    qr.scan_alloc_failed = 0;
    qr.arena_waiting = 0;
    qr.area_valid = 0;
    FM_RecipeQrScan_probe.area_width = FM_RecipeQrScan_probe.area_height = 0;
    if (qr.acquired) {
        /* A failed load needs its reference dropped before the retry in
         * arm_step can name a pack; the loaded case unloads here. FM_Tasks_stop
         * above already stopped the only task that ran extension code. */
        FM_Extension_release(LOADER_ID);
        qr.acquired = 0;
        qr.decoder = 0;
        qr.nopack_tried = 0;
        FM_RecipeQrScan_probe.extension_status = FM_EXTENSION_UNLOADED;
        FM_RecipeQrScan_probe.extension_error = 0;
    }
    if (!qr.worker_task && !qr.scan && !qr.acquired) {
        /* Stop first, then clear the flag: a start() in between either sees
         * the flag still set (and is caught by the recheck) or restarts the
         * timer after this stop. */
        (void)x70_timer_stop(&qr.supervisor_timer);
        __atomic_store_n(&qr.supervisor_started, 0, __ATOMIC_RELEASE);
        if (__atomic_load_n(&qr.want_armed, __ATOMIC_ACQUIRE))
            (void)start_supervisor();
        return 1;
    }
    return 0;
}

int FM_RecipeQrScan_start(void)
{
    if (x70_lifetime_stopping())
        return -1;
    /* A worker pass that outlived the last stop may have left a result. */
    __atomic_store_n(&qr.result_ready, 0, __ATOMIC_RELEASE);
    FM_RecipeQrScan_probe.result_ready = 0;
    qr.scan_alloc_failed = 0;
    qr.start_frames = FM_RecipeQrScan_probe.frames_seen;
    qr.start_refused = FM_RecipeQrScan_probe.layout_refused;
    qr.start_copies = FM_RecipeQrScan_probe.copies;
    __atomic_store_n(&qr.want_armed, 1, __ATOMIC_RELEASE);
    return start_supervisor() ? -1 : 0;
}

void FM_RecipeQrScan_stop(void)
{
    __atomic_store_n(&qr.want_armed, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&qr.result_ready, 0, __ATOMIC_RELEASE);
    FM_RecipeQrScan_probe.result_ready = 0;
    FM_RecipeQrScan_probe.result_length = 0;
    (void)start_supervisor();     /* the tick performs the release, then stops itself */
}

int FM_RecipeQrScan_poll(char *url, int capacity)
{
    int length;

    if (!url || capacity <= 0)
        return -1;
    if (!qr.want_armed)
        return -1;
    if (start_supervisor())
        return -1;
    if (!__atomic_load_n(&qr.result_ready, __ATOMIC_ACQUIRE))
        return 0;
    length = qr.result_length;
    if (length <= 0 || length >= capacity)
        return -1;
    memcpy(url, qr.result_url, (size_t)length);
    url[length] = 0;
    __atomic_store_n(&qr.result_ready, 0, __ATOMIC_RELEASE);
    FM_RecipeQrScan_probe.result_ready = 0;
    return length;
}

int FM_RecipeQrScan_area(struct FM_RecipeQrScanArea *area)
{
    if (!area || !qr.want_armed || !__atomic_load_n(&qr.area_valid, __ATOMIC_ACQUIRE))
        return 0;
    *area = qr.area;
    return 1;
}

int FM_RecipeQrScan_status(void)
{
    unsigned int frames, refused, copies;
    if (!qr.want_armed)
        return FM_QR_SCAN_OK;
    if (!__atomic_load_n(&qr.supervisor_started, __ATOMIC_ACQUIRE))
        return FM_QR_SCAN_ERR_TIMER;
    if (__atomic_load_n(&qr.area_valid, __ATOMIC_ACQUIRE))
        return FM_QR_SCAN_OK;
    if (FM_RecipeQrScan_probe.extension_status == FM_EXTENSION_FAILED)
        return FM_QR_SCAN_ERR_EXTENSION;
    if (qr.scan_alloc_failed)
        return FM_QR_SCAN_ERR_MEMORY;
    frames = FM_RecipeQrScan_probe.frames_seen - qr.start_frames;
    refused = FM_RecipeQrScan_probe.layout_refused - qr.start_refused;
    copies = FM_RecipeQrScan_probe.copies - qr.start_copies;
    if (frames && !copies && refused >= frames)
        return FM_QR_SCAN_ERR_LAYOUT;
    if (qr.acquired && qr.decoder && qr.worker_task && !frames)
        return FM_QR_SCAN_ERR_NO_FRAMES;
    return FM_QR_SCAN_LOADING;
}

static void supervisor_tick(void)
{
    unsigned int request = FM_RecipeQrScan_probe.request;

    if (request == FM_QR_SCAN_REQUEST_START) {
        FM_RecipeQrScan_probe.start_result = FM_RecipeQrScan_start();
        FM_RecipeQrScan_probe.request = FM_QR_SCAN_REQUEST_NONE;
        FM_RecipeQrScan_probe.request_done++;
    } else if (request == FM_QR_SCAN_REQUEST_POLL) {
        FM_RecipeQrScan_probe.poll_result =
            FM_RecipeQrScan_poll((char *)FM_RecipeQrScan_probe.url, FM_QR_SCAN_URL_CAPACITY);
        FM_RecipeQrScan_probe.request = FM_QR_SCAN_REQUEST_NONE;
        FM_RecipeQrScan_probe.request_done++;
    } else if (request == FM_QR_SCAN_REQUEST_STOP) {
        FM_RecipeQrScan_stop();
        FM_RecipeQrScan_probe.request = FM_QR_SCAN_REQUEST_NONE;
        FM_RecipeQrScan_probe.request_done++;
    }

    if (qr.want_armed && photo_waits())
        (void)return_scratch();
    else if (qr.want_armed)
        (void)arm_step();
    else
        (void)disarm_step();
    update_probe_state();
}
XPP_STOCK_CALLBACK(supervisor_tick);
