/* USB WEBCAM: with the row ON, a tether USB connection presents the camera
 * as a standard USB video (UVC) webcam. The video is the camera's own
 * live-view JPEG stream, sent as MJPEG over the bulk IN endpoint at
 * 1024x768, 640x480 or 320x240. No driver or program is needed on the host.
 *
 * Fixed behavior:
 * - Row OFF: every USB connection is stock's. The function is offered but
 *   claims nothing.
 * - The row is not saved: it is OFF at every power-on.
 * - The row is the one switch. Only a tether connection can be claimed
 *   (lib/usb-function), so while the row is ON the camera is told to set
 *   every connection up as one, whatever connection mode the user chose.
 *   That setting is not written: the camera shows and saves the user's
 *   choice, and it decides again when the row is OFF.
 * - Stock's debug device wins over tether while configuration value 0xF7 is
 *   not 0. Row ON clears that value in the running camera and remembers it;
 *   row OFF puts it back, only if the row was what cleared it. Nothing is
 *   saved, so a power cycle also restores it.
 * - A row change takes effect at the next cable plug: with a cable in, all of
 *   it waits until the cable is out (connection_changed).
 * - The host controls the camera only while frames run (lib/live-frames).
 *
 * One payload per frame: a 2-byte header, then the JPEG, straight from the
 * camera's frame memory (lib/uvc's packetizer). No frame is copied. */
#include "fm_camera_config.h"
#include "fm_camera_model.h"
#include "fm_live_frames.h"
#include "fm_usb_function.h"
#include "fm_uvc.h"
#include "usb_id.h"
#include "usb_webcam.h"

enum {
    USB_DEBUG_CONFIG = 0xf7,    /* stock's USB debugging configuration value */
    STAGE_BYTES = 1024,         /* the largest max packet size (SuperSpeed) */
};

/* The row. A walkthrough reads it by this name. */
static volatile int usb_webcam_row;
static uint8_t debug_value, debug_cleared;
static uint8_t claiming;        /* the row as the camera's current connection, or the next, goes by it */

static struct uvc_ctrl control;
static struct uvc_pump pump;
/* Whole cache lines of its own: the camera cleans the cache over each
 * transfer's memory. */
static uint8_t stage[STAGE_BYTES] __attribute__((aligned(64)));
static uint32_t packet;         /* the endpoint's max packet size for this stream */
static uint8_t streaming;       /* the host committed and has not stopped */
static uint8_t loaded;          /* a frame is in the packetizer */
static uint8_t busy;            /* a transfer is in flight */
static uint8_t frame_id;        /* toggles with every frame sent or cut */

int FM_UsbWebcam_row(void)
{
    return usb_webcam_row;
}

void FM_UsbWebcam_setRow(int on)
{
    on = on != 0;
    if (on == usb_webcam_row)
        return;
    usb_webcam_row = on;
    FM_UsbFunction_wantConnection(on);
}

/* Stock's debug device wins over the webcam while its configuration value is
 * set, and stock looks at the value again when the cable comes out: a change
 * during a connection would send the unplug the wrong way, and the camera's
 * own screens would go on as if the cable were in. So the value changes with
 * the connection the camera sets up, between connections. Twice in a row does
 * no harm. */
static void connection_changed(int wanted)
{
    claiming = wanted != 0;
    if (wanted) {
        uint8_t value = FM_CameraConfig_read(USB_DEBUG_CONFIG);
        if (value) {
            debug_value = value;
            debug_cleared = 1;
            FM_CameraConfig_set(USB_DEBUG_CONFIG, 0);
        }
    } else if (debug_cleared) {
        debug_cleared = 0;
        FM_CameraConfig_set(USB_DEBUG_CONFIG, debug_value);
    }
}

/* Start the next transfer of the loaded frame, unless one is in flight. */
static void send(void)
{
    const uint8_t *buffer;
    uint32_t length;
    if (!streaming || !loaded || busy || !uvc_pump_next(&pump, &buffer, &length))
        return;
    if (FM_UsbFunction_inStart(buffer, length))
        busy = 1;
}

static void frame_ready(const uint8_t *const *chunk, const uint32_t *bytes, uint32_t count)
{
    pump.fid = frame_id;
    /* A frame the descriptor did not promise room for is dropped. */
    if (!streaming ||
        !uvc_pump_load(&pump, chunk, bytes, count, packet, stage, uvc_frame_max_size(control.frame))) {
        FM_LiveFrames_release();
        return;
    }
    loaded = 1;
    send();
}

static void stream_stop(void)
{
    if (streaming && loaded)
        frame_id ^= 1;          /* the cut frame and the next one differ */
    streaming = 0;
    loaded = 0;
    busy = 0;
    FM_LiveFrames_stop();
}

static void stream_start(void)
{
    const struct uvc_frame_size *size = uvc_frame_size(control.frame);
    packet = FM_UsbFunction_inMaxPacket();
    if (!size || !packet || packet > STAGE_BYTES)
        return;
    streaming = 1;
    loaded = 0;
    busy = 0;
    FM_LiveFrames_start(size->width, size->height, frame_ready);
}

/* A new connection, or the end of one: nothing of the last stream stands. */
static void forget(void)
{
    FM_LiveFrames_reset();
    uvc_ctrl_init(&control);
    streaming = 0;
    loaded = 0;
    busy = 0;
}

static int claim(void)
{
    forget();
    return claiming;
}

static void device(uint8_t *descriptor)
{
    uvc_patch_device(descriptor, USB_WEBCAM_VENDOR_ID, USB_WEBCAM_PRODUCT_ID);
}

/* The video function carries the product string's index as its name: a host
 * that lists a video function by its own name shows the same text. */
static uint32_t configuration(const uint8_t *stock, uint32_t stock_length, uint8_t product_string, uint8_t *out,
                              uint32_t capacity)
{
    return uvc_build_config(stock, stock_length, product_string, out, capacity);
}

/* "Fujimod <camera model> Webcam": what the host lists the camera as. */
static uint32_t product(uint8_t *out, uint32_t capacity)
{
    const char *const parts[] = {"Fujimod ", FM_CameraModel_name, " Webcam"};
    return uvc_build_string(parts, sizeof parts / sizeof parts[0], out, capacity);
}

static enum FM_UsbFunctionReply setup(const struct FM_UsbFunctionSetup *request, void **data, uint32_t *length)
{
    switch (uvc_setup(&control, request->request_type, request->request, request->value, request->index,
                      request->length, data, length)) {
    case UVC_REPLY_ACK:
        return FM_UsbFunctionReply_ACK;
    case UVC_REPLY_DATA_OUT:
        return FM_UsbFunctionReply_DATA_OUT;
    case UVC_REPLY_DATA_IN:
        return FM_UsbFunctionReply_DATA_IN;
    default:
        return FM_UsbFunctionReply_STALL;
    }
}

/* A COMMIT starts the stream at the negotiated frame size; one that arrives
 * while frames flow stops first and starts again. */
static int data_received(void)
{
    int cut;
    if (!uvc_data_done(&control))
        return 0;
    cut = streaming && busy;
    stream_stop();
    stream_start();
    return cut;
}

static void in_done(int cut)
{
    busy = 0;
    if (!streaming || !loaded)
        return;
    if (cut || pump.done) {
        frame_id ^= 1;
        loaded = 0;
        FM_LiveFrames_release();    /* the camera makes the next frame */
        return;
    }
    send();
}

static const struct FM_UsbFunction webcam = {
    .interface_count = 2,           /* VideoControl 0, VideoStreaming 1 */
    .in_interface = 1,
    .claim = claim,
    .closed = forget,
    .device = device,
    .configuration = configuration,
    .product = product,
    .setup = setup,
    .data_received = data_received,
    .in_reset = stream_stop,
    .in_done = in_done,
    .connection_changed = connection_changed,
};

void FM_UsbWebcam_offer(void)
{
    FM_UsbFunction_offer(&webcam);
}
