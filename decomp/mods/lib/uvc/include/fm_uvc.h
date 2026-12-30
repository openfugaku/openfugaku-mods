#ifndef FM_UVC_H
#define FM_UVC_H

#include <stdint.h>

/* USB Video Class 1.10 over one bulk IN endpoint, MJPEG only. Pure code: no
 * camera, no USB controller and no storage of its own. The caller owns the
 * control state, the frame state and the staging buffer. */

/* What a control request needs from the device's control endpoint. */
enum uvc_reply {
    UVC_REPLY_ACK = 0,      /* no data stage */
    UVC_REPLY_STALL,        /* refuse the request */
    UVC_REPLY_DATA_OUT,     /* receive *len bytes into *data, then call uvc_data_done */
    UVC_REPLY_DATA_IN,      /* send *len bytes from *data */
};

enum {
    UVC_PROBE_LEN = 34,     /* the UVC 1.10 probe/commit block */
    UVC_MAX_CHUNKS = 10,    /* memory chunks of one frame, the pad byte included */
    UVC_FRAME_COUNT = 3,    /* frame sizes the descriptor declares; frame index 1..3 */
    UVC_DEVICE_LEN = 18,    /* a USB device descriptor */
    UVC_CONFIG_MAX = 256,   /* room for the configuration at any speed */
};

struct uvc_frame_size {
    uint16_t width, height;
    uint32_t max_bytes;     /* largest JPEG the descriptor declares for it */
};

struct uvc_ctrl {
    uint8_t frame;          /* negotiated frame index, 1..UVC_FRAME_COUNT */
    uint8_t last_error;     /* UVC request error code, cleared when read */
    uint8_t pending_cs;     /* control selector of the SET_CUR being received */
    uint8_t pending_len;
    uint8_t tx[UVC_PROBE_LEN + 2];
    uint8_t rx[64];
};

struct uvc_pump {
    const uint8_t *ptr[UVC_MAX_CHUNKS];
    uint32_t len[UVC_MAX_CHUNKS];
    uint8_t n, idx, fid, started, done, pad;
    uint32_t off, mp;
    uint8_t *stage;
};

/* The frame size behind a frame index, or null for an index outside
 * 1..UVC_FRAME_COUNT. */
const struct uvc_frame_size *uvc_frame_size(uint32_t frame);
uint32_t uvc_frame_max_size(uint8_t frame);

/* Build the UVC configuration descriptor from the stock one: the header
 * values and the bulk IN endpoint (with its SuperSpeed companion) are copied
 * from `stock`, everything else is the video function. `name_string` is the
 * index of the string descriptor that names the video function to the host
 * (the interface association's iFunction and the VideoControl interface's
 * iInterface), 0 for none; a device may give its product string's index.
 * Returns the length, or 0 when `stock` has no bulk IN endpoint or `cap` is
 * too small. */
uint32_t uvc_build_config(const uint8_t *stock, uint32_t stock_len, uint8_t name_string, uint8_t *out,
                          uint32_t cap);
/* Turn a device descriptor into the video device's: the interface association
 * class triple and the given ids. Everything else stays as it is. */
void uvc_patch_device(uint8_t *dev, uint16_t vid, uint16_t pid);
/* A USB string descriptor of the ASCII texts in `parts` joined in order.
 * Returns its length, or 0 when it does not fit in `cap` or in 255 bytes. */
uint32_t uvc_build_string(const char *const *parts, uint32_t count, uint8_t *out, uint32_t cap);

void uvc_ctrl_init(struct uvc_ctrl *c);
/* One class request on the control endpoint (bmRequestType, bRequest, wValue,
 * wIndex, wLength). */
enum uvc_reply uvc_setup(struct uvc_ctrl *c, uint8_t type, uint8_t req, uint32_t value, uint32_t index,
                         uint32_t length, void **data, uint32_t *len);
/* After the data stage of UVC_REPLY_DATA_OUT. 1: a COMMIT was accepted and
 * streaming starts at c->frame. */
int uvc_data_done(struct uvc_ctrl *c);

/* Load one frame: `count` chunks, at most UVC_MAX_CHUNKS - 1. `mp` is the
 * endpoint's max packet size and `stage` a buffer of `mp` bytes. Set p->fid
 * before the call. 0: no chunks, an empty frame, or one above `max_size`. */
int uvc_pump_load(struct uvc_pump *p, const uint8_t *const *ptr, const uint32_t *len, uint32_t count, uint32_t mp,
                  uint8_t *stage, uint32_t max_size);
/* The next bulk transfer of the frame; 0 when the frame is finished. Every
 * transfer but the last is a multiple of `mp`, the last is short. `stage` is
 * reused by the next call, so call it only after the transfer completed. */
int uvc_pump_next(struct uvc_pump *p, const uint8_t **buf, uint32_t *len);

#endif
