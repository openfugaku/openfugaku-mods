#include "fm_work.h"
#include "live_view.h"
#include "capture.h"
#include "scan.h"
#include "review.h"
#include "capture/record/display_buffer_state.h"
#include "control/af/profile/profile_policy.h"
#include "ui/record/ui_input_settings.h"
#include "fm_extension.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "fm_tasks.h"
#include "x70_lifetime.h"
#include "fm_stack_budget.h"
#include "fm_wifi_heap.h"

#define LOADER FM_EXTENSION_RECIPE_QR_IMPORT
#define SCAN_INTERVAL_MS 200
#define REVIEW_DISMISS_DELAY_MS 500
#define WORKER_STACK_BYTES 8192
#define WORKER_RETRY_MS 20
#define UI_CREC_OPERATION 70
#define UI_CREC_HALF_PRESS 7
#define S1_FOCUS_SUCCEEDED 1

extern unsigned short ui_current_operation_status[];

static X70_SHARED volatile unsigned int enabled;
static X70_SHARED volatile unsigned int busy;
static X70_SHARED unsigned int acquired;
static X70_SHARED unsigned int armed;
static X70_SHARED unsigned int copied;
static X70_SHARED int copied_held;
static X70_SHARED int focus_scanned;
static X70_SHARED enum FM_RecipeQrDetection copied_detection;
/* Posting to the overlay task does not mean a review reached the display.
 * Only the overlay owner acknowledges a held shot. */
static X70_SHARED volatile int handled_capture;

void FM_RecipeQr_reviewPresented(void)
{
    WRITE(handled_capture, 1);
}
static X70_SHARED int width;
static X70_SHARED int height;
static X70_SHARED int wanted_width;
static X70_SHARED int wanted_height;
static X70_SHARED const struct FM_RecipeQrImport *decoder;
static X70_SHARED struct FM_RecipeQrScan *scan;
static X70_SHARED FM_TaskId worker_task;
static X70_SHARED void *worker_stack;

/* The scanner needs more of stock's heap than Wi-Fi leaves (lib/wifi), so
 * it stops while the Wi-Fi driver is on and continues afterwards. It keeps
 * its pixels meanwhile: beside them the driver still fits, and after it the
 * heap can be too divided to give them again. */
static X70_SHARED void *pixels;
static X70_SHARED size_t pixel_bytes;

static int scanning(void)
{
    return READ(enabled) && !FM_WifiHeap_driverOn();
}

static void run(void);
FM_WORK_DEFINE(live_view_work, run, FM_PHASE_OVERLAYS);

static void resize(int new_width, int new_height)
{
    if (width == new_width && height == new_height && scan)
        return;
    if (scan)
        decoder->destroy(scan);
    width = new_width;
    height = new_height;
    scan = 0;
    size_t bytes = FM_RECIPE_QR_PIXEL_BYTES(width, height);
    if (bytes != pixel_bytes) {
        x70_free(pixels);
        pixels = x70_malloc((unsigned int)bytes);
        pixel_bytes = pixels ? bytes : 0;
    }
    if (pixels)
        scan = decoder->create(width, height, pixels);
}

static void copy_held_review(void)
{
    /* Stock holds this displayed still until the first review is resolved.
     * Its live frame preparation call can precede entry into phase 4. */
    int stride = READ(s53c_display_buffers.stride);
    int extent = READ(s53c_display_buffers.extent);
    uintptr_t address = READ(s53c_display_buffers.primary_address);
    copied_detection = FM_RecipeQr_detectWhen();
    copied_held = 1;
    copied = 1;
    if (copied_detection != FM_QR_FOCUS_LOCK && address &&
        READ(s53c_display_buffers.format) == 3 && stride > 0 && extent > 0) {
        resize(stride, extent);
        if (scan && FM_RecipeQr_captureHeld() && decoder->copyFrame(
                scan, (const uint8_t *)address, (size_t)stride * 2))
            return;
    }
    /* An undecodable held still still needs the image-only actions. */
    copied_detection = FM_QR_FOCUS_LOCK;
}

FM_STACK_TASK(worker, WORKER_STACK_BYTES);
static void worker(void *unused)
{
    (void)unused;
    for (;;) {
        if (!FM_Tasks_park(worker_task, 0))
            return;
        if (!__sync_bool_compare_and_swap(&busy, 0, 1)) {
            (void)FM_Work_scheduleAfter(&live_view_work, WORKER_RETRY_MS);
            continue;
        }
        if (copied && scanning() && !x70_lifetime_stopping()) {
            copied = 0;
            int offered = 0;
            int candidates = copied_held && copied_detection == FM_QR_FOCUS_LOCK ?
                0 : decoder->detect(scan);
            for (int index = 0; index < candidates && scanning(); ++index) {
                struct FM_QrResult result;
                const char *json = decoder->read(scan, index, &result);
                if (json ? FM_RecipeQr_offer(json, result.length, copied_held, result.settings_id) :
                           FM_RecipeQr_offerAction(result.code, result.code_length, copied_held)) {
                    offered = 1;
                    break;
                }
            }
            if (!copied_held && !candidates)
                FM_RecipeQr_noDetection();
            if (copied_held && scanning() && !offered)
                (void)FM_RecipeQr_offer(0, 0, 1, 0);
        }
        __sync_lock_release(&busy);
        (void)FM_Work_scheduleAfter(&live_view_work,
            scanning() ? SCAN_INTERVAL_MS : 0);
    }
}

static int start_worker(void)
{
    worker_stack = x70_malloc(WORKER_STACK_BYTES);
    if (!worker_stack)
        return 0;
    const struct FM_TaskConfig config = {
        .channel = 0, .priority = 12, .stack_bytes = WORKER_STACK_BYTES,
        .entry = worker, .context = 0, .stack = worker_stack,
        .name = "recipe qr", .cores = 1,
    };
    if (FM_Tasks_start(&config, &worker_task))
        return 1;
    x70_free(worker_stack);
    worker_stack = 0;
    return 0;
}

static void run(void)
{
    if (!__sync_bool_compare_and_swap(&busy, 0, 1)) {
        (void)FM_Work_scheduleAfter(&live_view_work, WORKER_RETRY_MS);
        return;
    }

    int wake_worker = 0;
    if (!scanning()) {
        if (!FM_Tasks_stop(worker_task)) {
            __sync_lock_release(&busy);
            (void)FM_Work_scheduleAfter(&live_view_work, WORKER_RETRY_MS);
            return;
        }
        if (worker_stack)
            x70_free(worker_stack);
        worker_stack = 0;
        if (scan)
            decoder->destroy(scan);
        scan = 0;
        decoder = 0;
        width = height = wanted_width = wanted_height = 0;
        armed = copied = 0;
        handled_capture = copied_held = focus_scanned = 0;
        if (acquired) {
            acquired = 0;
            FM_Extension_release(LOADER);
        }
        if (!READ(enabled)) {
            x70_free(pixels);
            pixels = 0;
            pixel_bytes = 0;
        }
        FM_WifiHeap_give();
    } else if (!FM_WifiHeap_take()) {
        /* The driver started meanwhile. FM_WifiHeapFree comes when it stops. */
    } else if (!acquired) {
        acquired = FM_Extension_acquire(LOADER) == 0;
    } else if (!decoder) {
        const struct FM_RecipeQrImport *exports = FM_Extension_exports(LOADER);
        if (exports && start_worker()) {
            decoder = exports;
            armed = 1;
        }
    } else {
        if (FM_RecipeQr_captureHeld() && !READ(handled_capture) &&
            FM_RecipeQr_reviewBlocksScan()) {
            /* A live result may already be in flight when the shutter wins.
             * Wait for its callback before using the held display buffer. */
            __sync_lock_release(&busy);
            (void)FM_Work_scheduleAfter(&live_view_work, SCAN_INTERVAL_MS);
            return;
        }
        if ((!copied || !copied_held) && FM_RecipeQr_captureHeld() && !READ(handled_capture)) {
            armed = 0;
            copy_held_review();
        }
        if (copied) {
            wake_worker = 1;
        } else {
            if (wanted_width && (width != wanted_width || height != wanted_height))
                resize(wanted_width, wanted_height);
            armed = 1;
        }
    }

    __sync_lock_release(&busy);
    if (wake_worker)
        (void)FM_Tasks_wake(worker_task);
}

void FM_RecipeQr_liveViewEnable(int enable)
{
    FM_RecipeQr_reviewEnable(enable);
    __sync_lock_test_and_set(&enabled, enable != 0);
    FM_WifiHeap_want(enable);
    (void)FM_Work_schedule(&live_view_work);
}

void FM_RecipeQr_resumeAfterReview(void)
{
    /* The key closing the panel is still down. Give its native release
     * time to reach the UI before starting another decoder pass. */
    WRITE(armed, 0);
    (void)FM_Work_scheduleAfter(&live_view_work, REVIEW_DISMISS_DELAY_MS);
}

static void extension_changed(void)
{
    if (READ(enabled) && !READ(decoder))
        (void)FM_Work_schedule(&live_view_work);
}
FM_ON(FM_ExtensionChanged, extension_changed);

static void heap_turn(void)
{
    (void)FM_Work_schedule(&live_view_work);
}
FM_ON(FM_WifiHeapWanted, heap_turn);
FM_ON(FM_WifiHeapFree, heap_turn);

extern int s54hx_configure_result_geometry(int alternate);
extern int tu_0131fbe0_s53c_prepare_primary_display_buffer(
    const struct s53c_buffer_description *input, unsigned int *prepared);

int FM_RecipeQr_prepareDisplay(const struct s53c_buffer_description *input,
                               unsigned int *prepared)
{
    int status = tu_0131fbe0_s53c_prepare_primary_display_buffer(input, prepared);
    if (status || !input->enabled || !scanning() || !READ(armed) ||
        !__sync_bool_compare_and_swap(&busy, 0, 1))
        return status;

    /* Native rows are stored along the display's rotated vertical axis.
     * The descriptor carries the physical row pitch and row count. */
    int held = FM_RecipeQr_captureHeld();
    /* In MF the lens stays where the photographer set it on S1. In AF,
     * wait for the successful S1 result before taking the scanner frame. */
    int focused = READ(ui_current_operation_status[UI_CREC_OPERATION]) == UI_CREC_HALF_PRESS &&
                  (READ(ui_input_settings.focus_mode) == 0 ||
                   READ(s54_s1_outcome) == S1_FOCUS_SUCCEEDED);
    enum FM_RecipeQrDetection detection = FM_RecipeQr_detectWhen();
    if (!focused)
        focus_scanned = 0;
    int should_scan = held || detection == FM_QR_CONTINUOUS ||
                      (detection == FM_QR_FOCUS_LOCK && focused && !focus_scanned);
    if (!held)
        WRITE(handled_capture, 0);
    int dimensions_changed = input->stride != wanted_width || input->extent != wanted_height;
    if ((dimensions_changed || (should_scan && !READ(handled_capture) &&
         !FM_RecipeQr_reviewBlocksScan())) &&
        input->stride > 0 && input->extent > 0) {
        armed = 0;
        wanted_width = input->stride;
        wanted_height = input->extent;
        if (scan && wanted_width == width && wanted_height == height) {
            copied_held = held;
            copied_detection = detection;
            copied = decoder->copyFrame(scan, (const uint8_t *)(uintptr_t)input->address,
                                        (size_t)input->stride * 2);
            if (copied && !held && detection == FM_QR_FOCUS_LOCK)
                focus_scanned = 1;
        }
        (void)FM_Work_schedule(&live_view_work);
    }

    __sync_lock_release(&busy);
    return status;
}
FM_HOOK_CALL(s54hx_configure_result_geometry,
              tu_0131fbe0_s53c_prepare_primary_display_buffer, 1,
              FM_RecipeQr_prepareDisplay);

struct item_019c;
extern void overlay_initialize_resource_item(struct item_019c *item);
extern int overlay_prepare_event_view(unsigned int event, int source);

void FM_RecipeQr_reviewResource(struct item_019c *item)
{
    overlay_initialize_resource_item(item);
    if (READ(enabled) && READ(decoder) && FM_RecipeQr_captureHeld() &&
        !READ(handled_capture))
        (void)FM_Work_schedule(&live_view_work);
}
FM_HOOK_CALL(overlay_prepare_event_view, overlay_initialize_resource_item, 1,
              FM_RecipeQr_reviewResource);
