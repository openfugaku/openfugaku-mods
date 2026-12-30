/* Host checks of the X-Processor 4 provider when stock refuses a start: the camera's PC-shooting service is played
 * by the test, with stock's rule (no control while the UI has a request open), and the timer runs when the test
 * lets time pass. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../xp4/frames.c"
#include "fm_live_frames.h"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

enum { REFUSED_BY_STOCK = 0x80000008 };

volatile uint32_t ui_outstanding_requests[2];
volatile uint8_t usb_cable_state = 1;
static usb_pcsh_result_reply property_reply, live_reply;
static int host_control, live_view;         /* the camera's side */
static unsigned int asked, bad_starts;
static uint32_t answer;                     /* the open request's answer, on its way */
static usb_pcsh_result_reply *answer_to;
static uint32_t posted[4];
static unsigned int posts;
static const FM_Work *timer;
static unsigned int timer_ms, looked;

static int busy(void) { return ui_outstanding_requests[0] || ui_outstanding_requests[1]; }
static void answers(usb_pcsh_result_reply *slot, uint32_t result)
{
    CHECK(!answer_to);                      /* one request at a time */
    answer_to = slot;
    answer = result;
    asked++;
}
void FM_UsbFunction_onObject(FM_UsbFunctionObject wanted) { (void)wanted; }
void usb_pcsh_get_image_info(const char *text, usb_pcsh_image_info_reply reply) { (void)text, (void)reply; }
void usb_pcsh_del_image(const char *text, usb_pcsh_result_reply reply) { (void)text, (void)reply; }
void usb_pcsh_start_live_image(usb_pcsh_result_reply reply)
{
    live_reply = reply;
    if (host_control && busy())
        bad_starts++;
    live_view = host_control;
    answers(&live_reply, host_control ? 0 : (uint32_t)REFUSED_BY_STOCK);
}
void usb_pcsh_stop_live_image(usb_pcsh_result_reply reply)
{
    live_reply = reply;
    live_view = 0;
    answers(&live_reply, 0);
}
void usb_pcsh_set_dev_prop_value(uint32_t id, const void *data, uint32_t size, usb_pcsh_result_reply reply)
{
    CHECK(size == 2);
    property_reply = reply;
    if (id == PROPERTY_PRIORITY && !busy())
        host_control = *(const uint16_t *)data == PRIORITY_HOST;
    answers(&property_reply, busy() ? (uint32_t)REFUSED_BY_STOCK : 0);
}
void usb_pcsh_set_dev_prop_value_post(uint32_t result)
{
    CHECK(posts < 4);
    posted[posts++] = result;
}
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms)
{
    timer = work;                           /* one item: a new time replaces the old one */
    timer_ms = ms;
    return 1;
}

/* The USB task takes every answer there is. */
static void usb_task(void)
{
    while (posts || answer_to) {
        if (answer_to) {
            usb_pcsh_result_reply reply = *answer_to;
            answer_to = 0;
            reply(answer);
        } else {
            uint32_t result = posted[0];
            memmove(posted, posted + 1, --posts * sizeof posted[0]);
            property_reply(result);         /* stock has one slot: the last request's reply */
        }
    }
}
static int tick(void)
{
    const FM_Work *work = timer;
    timer = 0;
    if (!work)
        return 0;
    CHECK(timer_ms == LOOK_MS);
    looked++;
    work->run();
    return 1;
}
static void frame(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count)
{
    (void)chunk, (void)bytes, (void)count;
}
static void start(void)
{
    asked = looked = 0;
    FM_LiveFrames_start(640, 480, frame);
    usb_task();
}
static void end(void)
{
    FM_LiveFrames_stop();
    usb_task();
    CHECK(FM_LiveFrames_idle() && !live_view && !host_control);
    while (tick())
        ;
    usb_task();
    CHECK(FM_LiveFrames_idle() && !live_view && !host_control);
}

int main(void)
{
    unsigned int i;

    /* nothing open: frames at once, and no timer */
    start();
    CHECK(live_view && !timer);
    end();

    /* a request open for 0.13 s: nothing is asked meanwhile, live view starts right after */
    ui_outstanding_requests[0] = 0x1000;
    start();
    CHECK(!live_view && FM_LiveFrames_providerRefused());
    asked = 0;
    for (i = 0; i < 6; i++) {
        tick();
        usb_task();
        CHECK(!asked && !live_view);
    }
    ui_outstanding_requests[0] = 0;
    tick();
    CHECK(!asked && posts == 1);            /* the timer itself asks nothing: one message to the USB task */
    usb_task();
    CHECK(live_view && !timer);
    end();

    /* either word counts */
    ui_outstanding_requests[1] = 1;
    start();
    tick();
    usb_task();
    CHECK(!live_view && FM_LiveFrames_providerRefused());
    ui_outstanding_requests[1] = 0;
    tick();
    usb_task();
    CHECK(live_view);
    end();

    /* a photo keeps its request open for longer than a start waits: the start is over, the timer rests */
    ui_outstanding_requests[0] = 0x2000;
    start();
    while (tick())
        usb_task();
    CHECK(looked == LOOKS && FM_LiveFrames_idle() && !live_view && !timer && !posts);
    /* when it is over nothing starts by itself; the next start does */
    ui_outstanding_requests[0] = 0;
    CHECK(!tick() && !live_view);
    start();
    CHECK(live_view);
    end();

    /* a new request each time the camera looked ready: asked a few times, then over */
    ui_outstanding_requests[0] = 0x1000;
    start();
    for (i = 0; FM_LiveFrames_providerRefused(); i++) {
        ui_outstanding_requests[0] = 0;
        tick();
        ui_outstanding_requests[0] = 0x1000;
        usb_task();
        CHECK(i < 10);
    }
    CHECK(FM_LiveFrames_idle() && !live_view && !timer);

    /* the computer stops, or the cable goes, while it waits: the timer says nothing */
    start();
    end();
    ui_outstanding_requests[0] = 0x1000;
    start();
    usb_cable_state = 0;
    ui_outstanding_requests[0] = 0;
    CHECK(tick() && !posts && !timer && !live_view);
    usb_cable_state = 1;
    FM_LiveFrames_reset();                  /* the next connection's claim */
    start();
    CHECK(live_view);
    end();

    /* the stop comes when the timer's message is already on its way */
    ui_outstanding_requests[0] = 0x1000;
    start();
    ui_outstanding_requests[0] = 0;
    tick();
    CHECK(posts == 1);
    asked = 0;
    FM_LiveFrames_stop();
    usb_task();
    CHECK(!asked && FM_LiveFrames_idle() && !live_view);

    /* and when a new start has a request open: the message is no answer to it */
    ui_outstanding_requests[0] = 0x1000;
    start();
    ui_outstanding_requests[0] = 0;
    tick();
    FM_LiveFrames_stop();
    asked = 0;
    FM_LiveFrames_start(1024, 768, frame);
    property_reply(posted[0]);
    posts = 0;
    CHECK(asked == 1 && !live_view);
    usb_task();
    CHECK(live_view);
    end();

    CHECK(!bad_starts);
    puts("live-frames xp4 frames: ok");
    return 0;
}
