/* X-Processor 4 provider of lib/live-frames: stock's PC-shooting service,
 * used as a tether host uses it. Each request routine stores its reply, sends
 * one message to the service task and returns; the reply runs later on the
 * USB task. A name or a property value is handed over by pointer and has to
 * stay valid until the reply, so both live in static storage here. The
 * service answers only during a tether connection, which is when
 * lib/usb-function delivers the frame announcements too. */
#include "../include/fm_live_frames_provider.h"
#include "fm_usb_function.h"
#include "fm_work.h"

enum {
    PROPERTY_LIVE_SIZE = 0xd174,        /* PTP device property: live view image size */
    PROPERTY_PRIORITY = 0xd207,         /* PTP device property: who controls the camera */
    PRIORITY_CAMERA = 1, PRIORITY_HOST = 2,
    NAME_CAPACITY = 32,
    LOOK_MS = 20, LOOKS = 50,           /* how often the timer looks whether the UI is ready, for 1 s in all */
};
/* What the timer sends through the property request's reply. No answer of
 * stock's: those are 0 and 0x8000xxxx. */
enum { READY = 0x52454459, NOT_READY };

typedef void (*usb_pcsh_result_reply)(uint32_t result);
typedef void (*usb_pcsh_image_info_reply)(uint32_t count, const uint32_t *chunk_address, const uint32_t *chunk_size,
                                          const uint32_t *array2, const uint32_t *array3, uint32_t status);
extern void usb_pcsh_get_image_info(const char *name, usb_pcsh_image_info_reply reply);
extern void usb_pcsh_del_image(const char *name, usb_pcsh_result_reply reply);
extern void usb_pcsh_start_live_image(usb_pcsh_result_reply reply);
extern void usb_pcsh_stop_live_image(usb_pcsh_result_reply reply);
extern void usb_pcsh_set_dev_prop_value(uint32_t property, const void *data, uint32_t size,
                                        usb_pcsh_result_reply reply);
/* What the service answers that request with, from any task: the reply then
 * runs on the USB task. */
extern void usb_pcsh_set_dev_prop_value_post(uint32_t result);
extern volatile uint32_t ui_outstanding_requests[2];    /* one bit per request the UI sent and has no answer to */
extern volatile uint8_t usb_cable_state;                /* 1 while a cable is in */

/* The live sizes stock's live size property selects. */
static const struct {
    uint16_t width, height, value;
} sizes[] = {{1024, 768, 1}, {640, 480, 2}, {320, 240, 3}};

static char name[NAME_CAPACITY];        /* the announced frame's object name */
static uint16_t property;               /* the value of the property request in flight */

static void done(uint32_t result)
{
    if (result == READY || result == NOT_READY)
        FM_LiveFrames_providerReady(result == READY);
    else
        FM_LiveFrames_providerDone(result);
}

/* Stock's UI gives the control away only while no request of its own is under
 * way: a photo keeps one open until it is saved, and so does, for 0.13 s, the
 * live view rate it raises again after a time without an operation. So the
 * timer looks at those requests, and goes on for as long as the start is
 * waiting for it, the cable is in and there are looks left. It only looks, and
 * leaves one message for the USB task. Whether live view may start is asked of
 * stock again, from the beginning. */
static uint8_t looks;
static void look(void);
FM_WORK_DEFINE(live_frames_look, look, FM_PHASE_MAIN);

static int look_again(void)
{
    return FM_Work_scheduleAfter(&live_frames_look, LOOK_MS) >= 0;
}

static void look(void)
{
    int ready = !(ui_outstanding_requests[0] | ui_outstanding_requests[1]);
    if (!usb_cable_state || !FM_LiveFrames_providerRefused())
        return;
    if (!ready && --looks && look_again())
        return;
    usb_pcsh_set_dev_prop_value_post(ready ? READY : NOT_READY);
}

int FM_LiveFramesProvider_awaitReady(void)
{
    looks = LOOKS;
    return look_again();
}

/* A live frame is the object "Z:\LIVE<number>.JPG"; anything else stock
 * announces during a connection is not ours. */
static void object(const char *text, uint32_t bytes)
{
    static const char prefix[] = "Z:\\LIVE";
    unsigned int i;
    (void)bytes;
    for (i = 0; i < sizeof prefix - 1; i++)
        if (text[i] != prefix[i])
            return;
    if (!FM_LiveFrames_providerExpecting())
        return;
    for (i = 0; i < NAME_CAPACITY - 1 && text[i]; i++)
        name[i] = text[i];
    name[i] = 0;
    FM_LiveFrames_providerAnnounced();
}

static void set_property(uint32_t id, uint16_t value)
{
    property = value;
    usb_pcsh_set_dev_prop_value(id, &property, sizeof property, done);
}

int FM_LiveFramesProvider_size(uint32_t width, uint32_t height)
{
    unsigned int i;
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
        if (sizes[i].width == width && sizes[i].height == height) {
            FM_UsbFunction_onObject(object);
            set_property(PROPERTY_LIVE_SIZE, sizes[i].value);
            return 1;
        }
    return 0;
}

void FM_LiveFramesProvider_start(void)
{
    usb_pcsh_start_live_image(done);
}

void FM_LiveFramesProvider_stop(void)
{
    usb_pcsh_stop_live_image(done);
}

void FM_LiveFramesProvider_control(int host)
{
    set_property(PROPERTY_PRIORITY, host ? PRIORITY_HOST : PRIORITY_CAMERA);
}

/* The reply's arrays are stock's static copies of the frame's pieces: memory
 * address and size of each, in order. They stand until the next image info
 * reply, which comes only after this frame was given back. */
static void info(uint32_t count, const uint32_t *chunk_address, const uint32_t *chunk_size, const uint32_t *array2,
                 const uint32_t *array3, uint32_t status)
{
    (void)array2;
    (void)array3;
    FM_LiveFrames_providerFrame((const uint8_t *const *)chunk_address, chunk_size, count, status == 0);
}

void FM_LiveFramesProvider_fetch(void)
{
    usb_pcsh_get_image_info(name, info);
}

void FM_LiveFramesProvider_discard(void)
{
    usb_pcsh_del_image(name, done);
}
