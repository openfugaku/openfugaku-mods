/* Host checks of the USB WEBCAM feature: the row, the USB debugging
 * configuration value and the connection the row asks the camera for, what a
 * connection is told, and the stream from COMMIT
 * to the bytes on the bulk IN endpoint. The camera services are fakes that
 * record every call; lib/uvc is the real one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_camera_config.h"
#include "fm_camera_model.h"
#include "fm_live_frames.h"
#include "fm_usb_function.h"
#include "fm_uvc.h"
#include "usb_id.h"
#include "usb_webcam.h"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

const char FM_CameraModel_name[] = "X-S10";

/* lib/camera-config */
static uint8_t config[0x200];
static unsigned int config_writes;
static uint32_t config_last_offset;

uint8_t FM_CameraConfig_read(uint32_t offset)
{
    CHECK(offset < sizeof config);
    return config[offset];
}

void FM_CameraConfig_set(uint32_t offset, uint8_t value)
{
    CHECK(offset < sizeof config);
    config[offset] = value;
    config_last_offset = offset;
    config_writes++;
}

/* lib/usb-function */
static const struct FM_UsbFunction *function;
static uint32_t max_packet = 512;
static int connected = 1;
static uint8_t sent[2 * 1024 * 1024];
static uint32_t sent_bytes, transfers, in_flight, last_length;

void FM_UsbFunction_offer(const struct FM_UsbFunction *record)
{
    function = record;
}

static int connection_wanted;
static unsigned int connection_calls;

static int cable;                   /* a connection is up */
static int connection_told;         /* what the camera sets up now: the wish from before the connection */

/* The library's rule: a wish is told at once with no connection up, else when the connection has ended. */
static void tell(void)
{
    if (cable || connection_told == connection_wanted)
        return;
    connection_told = connection_wanted;
    function->connection_changed(connection_told);
}

void FM_UsbFunction_wantConnection(int want)
{
    connection_wanted = want;
    connection_calls++;
    tell();
}

uint32_t FM_UsbFunction_inMaxPacket(void)
{
    return max_packet;
}

int FM_UsbFunction_inStart(const void *buffer, uint32_t length)
{
    if (!connected)
        return 0;
    CHECK(!in_flight);                  /* one transfer at a time */
    CHECK(length && sent_bytes + length <= sizeof sent);
    memcpy(sent + sent_bytes, buffer, length);
    sent_bytes += length;
    last_length = length;
    transfers++;
    in_flight = 1;
    return 1;
}

/* lib/live-frames */
static unsigned int live_starts, live_stops, live_releases, live_resets;
static uint32_t live_width, live_height;
static FM_LiveFramesFrame live_frame;

void FM_LiveFrames_start(uint32_t width, uint32_t height, FM_LiveFramesFrame frame)
{
    live_starts++;
    live_width = width;
    live_height = height;
    live_frame = frame;
}

void FM_LiveFrames_stop(void) { live_stops++; }
void FM_LiveFrames_release(void) { live_releases++; }
void FM_LiveFrames_reset(void) { live_resets++; }

/* The host. */

static enum FM_UsbFunctionReply request(uint8_t type, uint8_t code, uint16_t value, uint16_t index, uint16_t length,
                                        void **data, uint32_t *size)
{
    struct FM_UsbFunctionSetup setup = {type, code, value, index, length};
    *data = 0;
    *size = 0;
    return function->setup(&setup, data, size);
}

enum { SET_CUR = 0x01, GET_CUR = 0x81, PROBE = 0x0100, COMMIT = 0x0200, STREAMING_INTERFACE = 1 };

/* SET_CUR of a 26-byte streaming control with this frame index. Returns what
 * data_received answered. */
static int set_streaming(uint16_t selector, uint8_t frame)
{
    void *data;
    uint32_t size;
    CHECK(request(0x21, SET_CUR, selector, STREAMING_INTERFACE, 26, &data, &size) == FM_UsbFunctionReply_DATA_OUT);
    CHECK(data && size == 26);
    memset(data, 0, 26);
    ((uint8_t *)data)[2] = 1;           /* bFormatIndex */
    ((uint8_t *)data)[3] = frame;       /* bFrameIndex */
    return function->data_received();
}

static int negotiate(uint8_t frame)
{
    CHECK(set_streaming(PROBE, frame) == 0);
    return set_streaming(COMMIT, frame);
}

/* Complete transfers until the feature starts no more. */
static void drain(void)
{
    while (in_flight) {
        in_flight = 0;
        function->in_done(0);
    }
}

static uint8_t picture[3][70000];

static void fill_picture(void)
{
    for (unsigned int c = 0; c < 3; c++)
        for (unsigned int i = 0; i < sizeof picture[c]; i++)
            picture[c][i] = (uint8_t)(i * 7 + c * 31 + (i >> 8));
}

/* Lend a frame of these chunk sizes and return the payload's size. */
static uint32_t lend(uint32_t a, uint32_t b, uint32_t c)
{
    const uint8_t *chunk[3] = {picture[0], picture[1], picture[2]};
    uint32_t bytes[3] = {a, b, c};
    uint32_t count = c ? 3 : b ? 2 : 1;
    sent_bytes = 0;
    transfers = 0;
    live_frame(chunk, bytes, count);
    return a + b + c;
}

static void check_payload(uint32_t a, uint32_t b, uint32_t c, unsigned int frame_id)
{
    uint32_t total = a + b + c, padded = (total + 2) % max_packet == 0;
    CHECK(sent_bytes == total + 2 + padded);
    CHECK(sent[0] == 2 && sent[1] == (0x80 | 0x02 | frame_id));     /* header: end of header, end of frame, FID */
    CHECK(!memcmp(sent + 2, picture[0], a));
    CHECK(!memcmp(sent + 2 + a, picture[1], b));
    CHECK(!memcmp(sent + 2 + a + b, picture[2], c));
    CHECK(last_length % max_packet != 0);                           /* the payload ends in a short packet */
}

static void row_and_usb_debugging(void)
{
    enum { DEBUG = 0xf7 };
    /* OFF at power-on: the camera connects as the user's setting says */
    CHECK(FM_UsbWebcam_row() == 0);
    CHECK(function->claim() == 0);
    CHECK(connection_wanted == 0 && connection_calls == 0);

    /* USB debugging was on: ON clears it in the running camera, OFF puts it back */
    config[DEBUG] = 1;
    FM_UsbWebcam_setRow(1);
    CHECK(FM_UsbWebcam_row() == 1 && config[DEBUG] == 0 && config_writes == 1 && config_last_offset == DEBUG);
    /* ... and asks the camera for the connection the webcam can take: the one switch */
    CHECK(connection_wanted == 1 && connection_calls == 1);
    FM_UsbWebcam_setRow(1);             /* ON again changes nothing */
    CHECK(config_writes == 1 && connection_calls == 1);
    CHECK(function->claim() == 1);
    FM_UsbWebcam_setRow(0);
    CHECK(FM_UsbWebcam_row() == 0 && config[DEBUG] == 1 && config_writes == 2);
    CHECK(connection_wanted == 0 && connection_calls == 2);    /* the user's setting decides again */
    FM_UsbWebcam_setRow(0);             /* OFF again changes nothing */
    CHECK(config_writes == 2 && connection_calls == 2);
    CHECK(function->claim() == 0);

    /* the exact value comes back, not just "on" */
    config[DEBUG] = 3;
    FM_UsbWebcam_setRow(1);
    FM_UsbWebcam_setRow(0);
    CHECK(config[DEBUG] == 3 && config_writes == 4);

    /* USB debugging was off: the row never writes the value */
    config[DEBUG] = 0;
    FM_UsbWebcam_setRow(1);
    CHECK(config_writes == 4);
    /* ... not even when someone turned it on while the row was ON: that choice is theirs */
    config[DEBUG] = 1;
    FM_UsbWebcam_setRow(0);
    CHECK(config[DEBUG] == 1 && config_writes == 4);

    /* a remembered value is used once */
    FM_UsbWebcam_setRow(1);             /* clears 1 */
    FM_UsbWebcam_setRow(0);             /* restores 1 */
    config[DEBUG] = 0;                  /* the user turns USB debugging off */
    FM_UsbWebcam_setRow(1);
    FM_UsbWebcam_setRow(0);
    CHECK(config[DEBUG] == 0 && config_writes == 6);

    /* no other configuration value was touched */
    for (unsigned int i = 0; i < sizeof config; i++)
        CHECK(i == DEBUG || config[i] == 0);
    /* the connection was asked for with every ON and given back with every OFF, USB debugging on or off */
    CHECK(connection_wanted == 0 && connection_calls == 10);

    /* a change with a connection up leaves USB debugging alone until that connection has ended: stock reads the
     * value again at the unplug. First ON during a debug connection, then OFF during the webcam's. */
    config[DEBUG] = 1;
    cable = 1;
    FM_UsbWebcam_setRow(1);
    CHECK(FM_UsbWebcam_row() == 1 && config[DEBUG] == 1 && config_writes == 6 && function->claim() == 0);
    cable = 0;
    tell();
    CHECK(config[DEBUG] == 0 && config_writes == 7 && function->claim() == 1);
    cable = 1;
    FM_UsbWebcam_setRow(0);
    CHECK(FM_UsbWebcam_row() == 0 && config[DEBUG] == 0 && config_writes == 7 && function->claim() == 1);
    cable = 0;
    tell();
    CHECK(config[DEBUG] == 1 && config_writes == 8 && function->claim() == 0);
    /* there and back during one connection: nothing to tell */
    cable = 1;
    FM_UsbWebcam_setRow(1);
    FM_UsbWebcam_setRow(0);
    cable = 0;
    tell();
    CHECK(config[DEBUG] == 1 && config_writes == 8);
    /* two of the camera's tasks notice the end at once */
    function->connection_changed(1);
    function->connection_changed(1);
    CHECK(config[DEBUG] == 0 && config_writes == 9);
    function->connection_changed(0);
    function->connection_changed(0);
    CHECK(config[DEBUG] == 1 && config_writes == 10);
    config[DEBUG] = 0;
}

static void descriptors(void)
{
    /* stock's tether configuration at high speed: one interface, bulk OUT 0x01, bulk IN 0x82, interrupt IN 0x83 */
    static const uint8_t stock[] = {
        9, 2, 39, 0, 1, 1, 0, 0xc0, 1,
        9, 4, 0, 0, 3, 6, 1, 1, 0,
        7, 5, 0x01, 2, 0x00, 0x02, 0,
        7, 5, 0x82, 2, 0x00, 0x02, 0,
        7, 5, 0x83, 3, 0x40, 0x00, 6,
    };
    uint8_t device[18] = {18, 1, 0x00, 0x02, 0, 0, 0, 64, 0xcb, 0x04, 0xe6, 0x02, 0, 1, 1, 2, 3, 1};
    uint8_t out[256];
    uint32_t size;

    function->device(device);
    CHECK(device[8] == (USB_WEBCAM_VENDOR_ID & 0xff) && device[9] == USB_WEBCAM_VENDOR_ID >> 8);
    CHECK(device[10] == (USB_WEBCAM_PRODUCT_ID & 0xff) && device[11] == USB_WEBCAM_PRODUCT_ID >> 8);
    CHECK(device[4] == 0xef && device[5] == 2 && device[6] == 1);  /* interface association device */
    CHECK(device[14] == 1 && device[15] == 2 && device[16] == 3);  /* the camera's string indexes stay */

    size = function->configuration(stock, sizeof stock, device[15], out, sizeof out);
    CHECK(size > sizeof stock && size <= sizeof out);
    CHECK(out[1] == 2 && (uint32_t)(out[2] | out[3] << 8) == size);
    CHECK(out[4] == function->interface_count && function->in_interface == STREAMING_INTERFACE);
    /* The video function is named by the product string: the interface
     * association's iFunction and the VideoControl interface's iInterface. */
    CHECK(out[9] == 8 && out[10] == 0x0b && out[16] == device[15]);
    CHECK(out[17] == 9 && out[18] == 4 && out[19] == 0 && out[25] == device[15]);
    /* Before the device descriptor was read there is no index to give. */
    CHECK(function->configuration(stock, sizeof stock, 0, out, sizeof out) == size && out[16] == 0 && out[25] == 0);
    CHECK(function->configuration(stock, 20, device[15], out, sizeof out) == 0);   /* not a descriptor it can use */

    size = function->product(out, sizeof out);
    {
        static const char name[] = "Fujimod X-S10 Webcam";
        CHECK(size == 2 + 2 * (sizeof name - 1) && out[0] == size && out[1] == 3);
        for (unsigned int i = 0; i < sizeof name - 1; i++)
            CHECK(out[2 + 2 * i] == name[i] && out[3 + 2 * i] == 0);
    }
}

static void stream(void)
{
    void *data;
    uint32_t size;
    unsigned int releases;

    FM_UsbWebcam_setRow(1);
    live_resets = 0;
    CHECK(function->claim() == 1 && live_resets == 1);      /* a connection starts from nothing */

    /* requests reach lib/uvc: a PROBE read has 26 bytes, an unknown one stalls */
    CHECK(request(0xa1, GET_CUR, PROBE, STREAMING_INTERFACE, 26, &data, &size) == FM_UsbFunctionReply_DATA_IN);
    CHECK(data && size == 26);
    CHECK(request(0x21, 0x55, 0, 7, 0, &data, &size) == FM_UsbFunctionReply_STALL);

    /* a PROBE alone starts nothing; COMMIT starts live frames at the negotiated size */
    CHECK(set_streaming(PROBE, 2) == 0 && live_starts == 0);
    CHECK(set_streaming(COMMIT, 2) == 0);
    CHECK(live_starts == 1 && live_width == 640 && live_height == 480);

    /* a frame in three chunks goes out as one payload, then is given back */
    fill_picture();
    releases = live_releases;
    lend(60000, 70000, 12345);
    CHECK(in_flight && live_releases == releases);          /* held while it is being sent */
    drain();
    check_payload(60000, 70000, 12345, 0);
    CHECK(live_releases == releases + 1);
    CHECK(transfers > 3);

    /* the next frame carries the other frame id; one chunk, smaller than a packet */
    lend(300, 0, 0);
    drain();
    check_payload(300, 0, 0, 1);
    CHECK(transfers == 1 && live_releases == releases + 2);

    /* a payload that would end on a packet boundary gets one more byte */
    lend(510, 512, 0);
    drain();
    check_payload(510, 512, 0, 0);

    /* a frame larger than the descriptor promised is given back unsent */
    {
        const uint8_t *chunk[1] = {picture[0]};
        uint32_t bytes[1] = {uvc_frame_max_size(2) + 1};
        releases = live_releases;
        sent_bytes = 0;
        live_frame(chunk, bytes, 1);
        CHECK(sent_bytes == 0 && !in_flight && live_releases == releases + 1);
    }
    /* so is one of more chunks than the packetizer holds */
    {
        const uint8_t *chunk[UVC_MAX_CHUNKS];
        uint32_t bytes[UVC_MAX_CHUNKS];
        for (unsigned int i = 0; i < UVC_MAX_CHUNKS; i++) {
            chunk[i] = picture[0];
            bytes[i] = 10;
        }
        live_frame(chunk, bytes, UVC_MAX_CHUNKS);
        CHECK(sent_bytes == 0 && !in_flight && live_releases == releases + 2);
    }

    /* the host cut a transfer short: the frame is dropped and given back, the next one has the other id */
    releases = live_releases;
    lend(60000, 0, 0);                  /* id 1 */
    in_flight = 0;
    function->in_done(1);
    CHECK(!in_flight && live_releases == releases + 1);
    lend(300, 0, 0);
    drain();
    check_payload(300, 0, 0, 0);

    /* the host resets the endpoint in mid-frame: live frames stop, nothing more is sent */
    lend(60000, 70000, 0);              /* id 1 */
    CHECK(in_flight);
    live_stops = 0;
    function->in_reset();
    CHECK(live_stops == 1);
    in_flight = 0;
    transfers = 0;
    function->in_done(0);               /* a completion that still arrives starts nothing */
    CHECK(!in_flight && transfers == 0);
    {
        const uint8_t *chunk[1] = {picture[0]};
        uint32_t bytes[1] = {300};
        releases = live_releases;
        live_frame(chunk, bytes, 1);    /* a frame that still arrives is given back */
        CHECK(!in_flight && transfers == 0 && live_releases == releases + 1);
    }

    /* the stream starts again clean, at another size, and the cut frame's id is not reused */
    live_starts = 0;
    CHECK(negotiate(1) == 0);
    CHECK(live_starts == 1 && live_width == 1024 && live_height == 768);
    lend(4000, 0, 0);
    drain();
    check_payload(4000, 0, 0, 0);

    /* a COMMIT in mid-frame: the transfer in flight is void, frames stop and start again */
    lend(60000, 0, 0);
    CHECK(in_flight);
    live_stops = 0;
    live_starts = 0;
    CHECK(negotiate(3) == 1);
    CHECK(live_stops == 1 && live_starts == 1 && live_width == 320 && live_height == 240);
    in_flight = 0;
    lend(200, 0, 0);
    drain();
    CHECK(sent_bytes == 202);

    /* the camera closes the function in mid-frame: everything is forgotten */
    lend(60000, 0, 0);
    live_resets = 0;
    function->closed();
    CHECK(live_resets == 1);
    in_flight = 0;
    transfers = 0;
    function->in_done(0);
    CHECK(transfers == 0);

    /* the next connection negotiates from the defaults again */
    CHECK(function->claim() == 1);
    CHECK(request(0xa1, GET_CUR, COMMIT, STREAMING_INTERFACE, 26, &data, &size) == FM_UsbFunctionReply_DATA_IN);
    CHECK(((uint8_t *)data)[3] == 1);

    /* an unconfigured camera has no packet size: COMMIT starts nothing */
    max_packet = 0;
    live_starts = 0;
    negotiate(1);
    CHECK(live_starts == 0);
    max_packet = 1024;                  /* SuperSpeed */
    negotiate(1);
    CHECK(live_starts == 1);
    lend(60000, 70000, 70000);
    drain();
    check_payload(60000, 70000, 70000, sent[1] & 1);

    /* the host halts the endpoint in mid-frame: the function is told as for a reset and the endpoint has no
     * packet size until the halt is cleared. Frames stop, a COMMIT in between starts nothing, and after the
     * clear (a reset again) the next COMMIT streams */
    lend(60000, 0, 0);
    CHECK(in_flight);
    live_stops = 0;
    live_starts = 0;
    function->in_reset();
    max_packet = 0;
    CHECK(live_stops == 1);
    in_flight = 0;
    transfers = 0;
    CHECK(negotiate(2) == 0);
    CHECK(live_starts == 0 && transfers == 0);
    function->in_reset();
    max_packet = 512;
    CHECK(live_starts == 0 && transfers == 0);
    CHECK(negotiate(2) == 0);
    CHECK(live_starts == 1 && live_width == 640 && live_height == 480);
    lend(500, 0, 0);
    drain();
    CHECK(sent_bytes == 502);

    /* the connection is gone under a frame: no transfer starts, and the next connection is clean */
    connected = 0;
    lend(300, 0, 0);
    CHECK(!in_flight && transfers == 0);
    connected = 1;
    CHECK(function->claim() == 1);

    /* row OFF: the next connection is stock's */
    FM_UsbWebcam_setRow(0);
    CHECK(function->claim() == 0);
}

int main(void)
{
    FM_UsbWebcam_offer();
    CHECK(function && function->interface_count == 2);
    row_and_usb_debugging();
    descriptors();
    stream();
    puts("usb-webcam host checks ok");
    return 0;
}
