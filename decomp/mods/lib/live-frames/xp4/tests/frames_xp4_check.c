/* Host conformance check for decomp/mods/lib/live-frames/xp4/frames.c.
 *
 * Exercises every provider entry point against stubbed stock PC-shooting
 * service routines: size selection and rejection, static lifetime of property
 * values and object names across async callbacks, Z:\LIVE prefix filtering and
 * truncation, start/stop/control calls, image info chunk forwarding (ok=1 and
 * ok=0), and delete-image release. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_live_frames_provider.h"
#include "fm_usb_function.h"
#include "fm_work.h"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

typedef void (*usb_pcsh_result_reply)(uint32_t result);
typedef void (*usb_pcsh_image_info_reply)(uint32_t count, const uint32_t *chunk_address, const uint32_t *chunk_size,
                                          const uint32_t *array2, const uint32_t *array3, uint32_t status);

static FM_UsbFunctionObject registered_object;
static unsigned int on_object_calls;

void FM_UsbFunction_onObject(FM_UsbFunctionObject listener)
{
    registered_object = listener;
    on_object_calls++;
}

static unsigned int set_prop_calls, start_calls, stop_calls, info_calls, del_calls;
static uint32_t last_prop_id, last_prop_size;
static const uint16_t *pending_prop_ptr;
static usb_pcsh_result_reply pending_result_cb;
static const char *pending_name_ptr;
static usb_pcsh_image_info_reply pending_info_cb;

void usb_pcsh_set_dev_prop_value(uint32_t property, const void *data, uint32_t size,
                                 usb_pcsh_result_reply reply)
{
    set_prop_calls++;
    last_prop_id = property;
    last_prop_size = size;
    pending_prop_ptr = (const uint16_t *)data;
    pending_result_cb = reply;
}

void usb_pcsh_start_live_image(usb_pcsh_result_reply reply)
{
    start_calls++;
    pending_result_cb = reply;
}

void usb_pcsh_stop_live_image(usb_pcsh_result_reply reply)
{
    stop_calls++;
    pending_result_cb = reply;
}

void usb_pcsh_get_image_info(const char *name, usb_pcsh_image_info_reply reply)
{
    info_calls++;
    pending_name_ptr = name;
    pending_info_cb = reply;
}

void usb_pcsh_del_image(const char *name, usb_pcsh_result_reply reply)
{
    del_calls++;
    pending_name_ptr = name;
    pending_result_cb = reply;
}

/* Stubbed globals and hooks added for FM_LiveFramesProvider_awaitReady(). */
volatile uint32_t ui_outstanding_requests[2];
volatile uint8_t usb_cable_state;

static unsigned int post_calls, schedule_calls, ready_calls;
static uint32_t last_posted_result;
static const FM_Work *scheduled_work;
static unsigned int scheduled_ms;
static int schedule_rc = 1;
static int refused;
static int last_ready = -1;

void usb_pcsh_set_dev_prop_value_post(uint32_t result)
{
    post_calls++;
    last_posted_result = result;
}

int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms)
{
    schedule_calls++;
    scheduled_work = work;
    scheduled_ms = ms;
    return schedule_rc;
}

int FM_LiveFrames_providerRefused(void)
{
    return refused;
}

void FM_LiveFrames_providerReady(int ready)
{
    ready_calls++;
    last_ready = ready;
}

/* Mock consumer callbacks from live_frames.c. */
static int expecting;
static unsigned int announced_calls, done_calls, frame_calls;
static uint32_t last_done_result;
static const uint8_t *const *last_chunks;
static const uint32_t *last_bytes;
static uint32_t last_count;
static int last_ok;

int FM_LiveFrames_providerExpecting(void)
{
    return expecting;
}

void FM_LiveFrames_providerAnnounced(void)
{
    announced_calls++;
}

void FM_LiveFrames_providerDone(uint32_t result)
{
    done_calls++;
    last_done_result = result;
}

void FM_LiveFrames_providerFrame(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count, int ok)
{
    frame_calls++;
    last_chunks = chunk;
    last_bytes = bytes;
    last_count = count;
    last_ok = ok;
}

static void check_size(uint32_t w, uint32_t h, uint16_t expected_val)
{
    unsigned int prev_prop = set_prop_calls;
    unsigned int prev_obj = on_object_calls;
    unsigned int prev_done = done_calls;
    CHECK(FM_LiveFramesProvider_size(w, h) == 1);
    CHECK(on_object_calls == prev_obj + 1 && registered_object != 0);
    CHECK(set_prop_calls == prev_prop + 1);
    CHECK(last_prop_id == 0xd174u && last_prop_size == sizeof(uint16_t));
    CHECK(pending_prop_ptr != 0 && *pending_prop_ptr == expected_val);
    pending_result_cb(0);
    CHECK(done_calls == prev_done + 1 && last_done_result == 0);
}

int main(void)
{
    /* Unsupported sizes start nothing and register no listener. */
    CHECK(FM_LiveFramesProvider_size(1920, 1080) == 0);
    CHECK(FM_LiveFramesProvider_size(1024, 480) == 0);
    CHECK(FM_LiveFramesProvider_size(0, 0) == 0);
    CHECK(set_prop_calls == 0 && on_object_calls == 0);

    /* All three supported live view sizes. */
    check_size(1024, 768, 1);
    check_size(640, 480, 2);
    check_size(320, 240, 3);

    /* Start and stop forward async replies cleanly. */
    FM_LiveFramesProvider_start();
    CHECK(start_calls == 1);
    pending_result_cb(0x80000008u);
    CHECK(done_calls == 4 && last_done_result == 0x80000008u);

    FM_LiveFramesProvider_stop();
    CHECK(stop_calls == 1);
    pending_result_cb(0);
    CHECK(done_calls == 5 && last_done_result == 0);

    /* Host / camera priority property 0xd207. */
    FM_LiveFramesProvider_control(1);
    CHECK(last_prop_id == 0xd207u && last_prop_size == sizeof(uint16_t) && *pending_prop_ptr == 2);
    pending_result_cb(0);
    FM_LiveFramesProvider_control(0);
    CHECK(last_prop_id == 0xd207u && last_prop_size == sizeof(uint16_t) && *pending_prop_ptr == 1);
    pending_result_cb(0);
    CHECK(done_calls == 7);

    /* Object filtering: non-live object and expecting=0 are ignored. */
    expecting = 1;
    registered_object("Z:\\DSCF0001.JPG", 14);
    registered_object("Z:\\LIVE", 7); /* wait: exact prefix matches */
    CHECK(announced_calls == 1);
    expecting = 0;
    registered_object("Z:\\LIVE0001.JPG", 14);
    CHECK(announced_calls == 1);

    /* Accepted object name is copied into static storage before caller buffer changes. */
    char caller_buf[64];
    strcpy(caller_buf, "Z:\\LIVE0042.JPG");
    expecting = 1;
    registered_object(caller_buf, (uint32_t)strlen(caller_buf));
    CHECK(announced_calls == 2);
    strcpy(caller_buf, "OVERWRITTEN!!!!");

    /* Fetch forwards the static copy and passes chunk pointers/sizes/ok through. */
    FM_LiveFramesProvider_fetch();
    CHECK(info_calls == 1 && strcmp(pending_name_ptr, "Z:\\LIVE0042.JPG") == 0);

    static const uint8_t pic_a[4] = {0xff, 0xd8, 1, 2};
    static const uint8_t pic_b[4] = {3, 4, 0xff, 0xd9};
    const uint8_t *const chunks[2] = {pic_a, pic_b};
    static const uint32_t sizes[2] = {4, 4};
    pending_info_cb(2, (const uint32_t *)(const void *)chunks, sizes, 0, 0, 0);
    CHECK(frame_calls == 1 && last_ok == 1 && last_count == 2);
    CHECK((const void *)last_chunks == (const void *)chunks && last_bytes == sizes);

    /* Nonzero status maps to ok=0. */
    pending_info_cb(2, (const uint32_t *)(const void *)chunks, sizes, 0, 0, 0x2002u);
    CHECK(frame_calls == 2 && last_ok == 0);

    /* Discard deletes the saved object name and forwards reply. */
    FM_LiveFramesProvider_discard();
    CHECK(del_calls == 1 && strcmp(pending_name_ptr, "Z:\\LIVE0042.JPG") == 0);
    pending_result_cb(0);
    CHECK(done_calls == 8 && last_done_result == 0);

    /* Overlong object names are truncated safely at NAME_CAPACITY - 1 (31 chars). */
    strcpy(caller_buf, "Z:\\LIVE0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    expecting = 1;
    registered_object(caller_buf, (uint32_t)strlen(caller_buf));
    CHECK(announced_calls == 3);
    FM_LiveFramesProvider_fetch();
    CHECK(info_calls == 2 && strlen(pending_name_ptr) == 31);
    CHECK(strncmp(pending_name_ptr, caller_buf, 31) == 0);

    /* Ensure pending_result_cb holds frames.c's done() for READY/NOT_READY checks. */
    FM_LiveFramesProvider_control(1);
    unsigned int done_before_ready = done_calls;

    /* awaitReady() schedules at 20 ms when schedule_rc >= 0, returns 0 when < 0. */
    schedule_rc = 1;
    CHECK(FM_LiveFramesProvider_awaitReady() == 1);
    CHECK(schedule_calls == 1 && scheduled_work != 0 && scheduled_ms == 20);
    schedule_rc = -1;
    CHECK(FM_LiveFramesProvider_awaitReady() == 0);
    CHECK(schedule_calls == 2);
    schedule_rc = 1;

    /* While busy with cable in and refused=1, look() reschedules until clear, then posts READY. */
    usb_cable_state = 1;
    refused = 1;
    ui_outstanding_requests[0] = 0x1000u;
    ui_outstanding_requests[1] = 0;
    CHECK(FM_LiveFramesProvider_awaitReady() == 1);
    unsigned int sched_base = schedule_calls;
    scheduled_work->run();
    CHECK(schedule_calls == sched_base + 1 && scheduled_ms == 20 && post_calls == 0);
    ui_outstanding_requests[0] = 0;
    scheduled_work->run();
    CHECK(schedule_calls == sched_base + 1 && post_calls == 1 && last_posted_result == 0x52454459u);
    pending_result_cb(last_posted_result);
    CHECK(ready_calls == 1 && last_ready == 1 && done_calls == done_before_ready);

    /* Exhausting all 50 looks with ui_outstanding_requests[1] != 0 posts NOT_READY. */
    ui_outstanding_requests[0] = 0;
    ui_outstanding_requests[1] = 1u;
    post_calls = 0;
    CHECK(FM_LiveFramesProvider_awaitReady() == 1);
    sched_base = schedule_calls;
    for (unsigned int i = 0; i < 49; i++) {
        scheduled_work->run();
        CHECK(post_calls == 0 && schedule_calls == sched_base + i + 1 && scheduled_ms == 20);
    }
    scheduled_work->run();
    CHECK(schedule_calls == sched_base + 49 && post_calls == 1 && last_posted_result == 0x5245445au);
    pending_result_cb(last_posted_result);
    CHECK(ready_calls == 2 && last_ready == 0 && done_calls == done_before_ready);

    /* When cable is out or refused=0, look() neither reschedules nor posts. */
    post_calls = 0;
    CHECK(FM_LiveFramesProvider_awaitReady() == 1);
    sched_base = schedule_calls;
    usb_cable_state = 0;
    refused = 1;
    scheduled_work->run();
    CHECK(schedule_calls == sched_base && post_calls == 0);

    usb_cable_state = 1;
    refused = 0;
    scheduled_work->run();
    CHECK(schedule_calls == sched_base && post_calls == 0);

    puts("live-frames xp4 host checks ok");
    return 0;
}
