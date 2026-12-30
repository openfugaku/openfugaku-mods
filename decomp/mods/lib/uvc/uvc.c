/* USB Video Class 1.10 over one bulk IN endpoint, MJPEG: descriptors, the
 * PROBE/COMMIT control requests and the bulk packetizer. Pure: every buffer
 * is the caller's. Layouts follow the USB Video Class 1.10 specification and
 * its MJPEG payload specification; nothing here comes from camera firmware. */
#include "fm_uvc.h"

#define LE16(v) (uint8_t)((v) & 0xff), (uint8_t)(((v) >> 8) & 0xff)
#define LE32(v) LE16((v) & 0xffff), LE16(((v) >> 16) & 0xffff)

enum {
    FRAME_INTERVAL = 333333,        /* 100 ns units: 30 frames a second, a ceiling */
    MIN_BIT_RATE = 1000000,
    CLOCK_HZ = 48000000,
    PAYLOAD_HEADER = 2,             /* bHeaderLength, bmHeaderInfo */
    HEADER_EOH = 0x80, HEADER_EOF = 0x02,
};

/* One list gives the frame descriptors and the negotiation limits. */
#define UVC_FRAMES(F) \
    F(1, 1024, 768, 1048576) \
    F(2, 640, 480, 524288) \
    F(3, 320, 240, 262144)

#define FRAME_SIZE(index, width, height, max) {width, height, max},
static const struct uvc_frame_size frames[UVC_FRAME_COUNT] = {UVC_FRAMES(FRAME_SIZE)};

/* VS_FRAME_MJPEG: still capture off, one discrete interval. The largest bit
 * rate is the largest frame at the shortest interval. */
#define FRAME_DESCRIPTOR(index, width, height, max) \
    0x1e, 0x24, 0x07, index, 0x00, LE16(width), LE16(height), LE32(MIN_BIT_RATE), LE32((max) * 8u * 30u), \
    LE32(max), LE32(FRAME_INTERVAL), 0x01, LE32(FRAME_INTERVAL),

enum {
    FUNCTION_NAME_OFFSET = 7,           /* iFunction of the interface association */
    CONTROL_NAME_OFFSET = 8 + 8,        /* iInterface of the VideoControl interface */
    VS_HEADER_OFFSET = 8 + 9 + 13 + 18 + 9 + 9,
    VS_ENDPOINT_OFFSET = VS_HEADER_OFFSET + 6,
    VS_TOTAL = 14 + 11 + 30 * UVC_FRAME_COUNT + 6,
};

/* Everything between the configuration header and the endpoint. */
static const uint8_t body[] = {
    /* interface association: interfaces 0-1, video interface collection, name set by the caller */
    0x08, 0x0b, 0x00, 0x02, 0x0e, 0x03, 0x00, 0x00,
    /* interface 0: VideoControl, no endpoint, name set by the caller */
    0x09, 0x04, 0x00, 0x00, 0x00, 0x0e, 0x01, 0x00, 0x00,
    /* VC header: UVC 1.10, 40 bytes of class descriptors, streaming interface 1 */
    0x0d, 0x24, 0x01, 0x10, 0x01, LE16(13 + 18 + 9), LE32(CLOCK_HZ), 0x01, 0x01,
    /* input terminal 1: camera, no controls */
    0x12, 0x24, 0x02, 0x01, 0x01, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
    /* output terminal 2: USB streaming, fed by terminal 1 */
    0x09, 0x24, 0x03, 0x02, 0x01, 0x01, 0x00, 0x01, 0x00,
    /* interface 1: VideoStreaming, one bulk endpoint */
    0x09, 0x04, 0x01, 0x00, 0x01, 0x0e, 0x02, 0x00, 0x00,
    /* VS input header: one format, the endpoint (set from stock's), terminal 2 */
    0x0e, 0x24, 0x01, 0x01, LE16(VS_TOTAL), 0x81, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00,
    /* MJPEG format 1, default frame 1 */
    0x0b, 0x24, 0x06, 0x01, UVC_FRAME_COUNT, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    UVC_FRAMES(FRAME_DESCRIPTOR)
    /* color matching: BT.709 primaries and transfer, BT.601 matrix */
    0x06, 0x24, 0x0d, 0x01, 0x01, 0x04,
};

static void copy(uint8_t *d, const uint8_t *s, uint32_t n)
{
    while (n--)
        *d++ = *s++;
}

static void put32(uint8_t *d, uint32_t v)
{
    d[0] = (uint8_t)v;
    d[1] = (uint8_t)(v >> 8);
    d[2] = (uint8_t)(v >> 16);
    d[3] = (uint8_t)(v >> 24);
}

const struct uvc_frame_size *uvc_frame_size(uint32_t frame)
{
    return frame >= 1 && frame <= UVC_FRAME_COUNT ? &frames[frame - 1] : 0;
}

uint32_t uvc_frame_max_size(uint8_t frame)
{
    const struct uvc_frame_size *size = uvc_frame_size(frame);
    return size ? size->max_bytes : 0;
}

uint32_t uvc_build_config(const uint8_t *stock, uint32_t stock_len, uint8_t name_string, uint8_t *out, uint32_t cap)
{
    uint32_t o = 0, ep = 0, eplen = 0, total;
    if (stock_len < 9 || stock[1] != 2)
        return 0;
    /* The bulk IN endpoint, with the SuperSpeed companion that follows it. */
    while (o + 2 <= stock_len && stock[o] >= 2 && o + stock[o] <= stock_len) {
        if (stock[o + 1] == 5 && stock[o] >= 7 && (stock[o + 2] & 0x80) && (stock[o + 3] & 3) == 2) {
            uint32_t next = o + stock[o];
            ep = o;
            eplen = stock[o];
            if (next + 2 <= stock_len && stock[next + 1] == 0x30 && stock[next] >= 2 && next + stock[next] <= stock_len)
                eplen += stock[next];
            break;
        }
        o += stock[o];
    }
    if (!eplen)
        return 0;
    total = 9 + (uint32_t)sizeof body + eplen;
    if (total > cap)
        return 0;
    copy(out, stock, 9);
    out[2] = (uint8_t)total;
    out[3] = (uint8_t)(total >> 8);
    out[4] = 2;                         /* two interfaces */
    out[6] = 0;                         /* no configuration string */
    copy(out + 9, body, sizeof body);
    out[9 + FUNCTION_NAME_OFFSET] = name_string;
    out[9 + CONTROL_NAME_OFFSET] = name_string;
    out[9 + VS_ENDPOINT_OFFSET] = stock[ep + 2];
    copy(out + 9 + sizeof body, stock + ep, eplen);
    return total;
}

void uvc_patch_device(uint8_t *dev, uint16_t vid, uint16_t pid)
{
    dev[4] = 0xef;                      /* miscellaneous device, common class, */
    dev[5] = 2;                         /* interface association descriptor */
    dev[6] = 1;
    dev[8] = (uint8_t)vid;
    dev[9] = (uint8_t)(vid >> 8);
    dev[10] = (uint8_t)pid;
    dev[11] = (uint8_t)(pid >> 8);
}

uint32_t uvc_build_string(const char *const *parts, uint32_t count, uint8_t *out, uint32_t cap)
{
    uint32_t length = 2, i;
    for (i = 0; i < count; i++) {
        const char *text = parts[i];
        for (; *text; text++) {
            if (length + 2 > cap || length + 2 > 255)
                return 0;
            out[length++] = (uint8_t)*text;
            out[length++] = 0;
        }
    }
    if (cap < 2)
        return 0;
    out[0] = (uint8_t)length;
    out[1] = 3;
    return length;
}

void uvc_ctrl_init(struct uvc_ctrl *c)
{
    c->frame = 1;
    c->last_error = 0;
    c->pending_cs = 0;
    c->pending_len = 0;
}

static void fill_probe(const struct uvc_ctrl *c, uint8_t *b)
{
    uint32_t i, max = uvc_frame_max_size(c->frame);
    for (i = 0; i < UVC_PROBE_LEN; i++)
        b[i] = 0;
    b[0] = 1;                           /* bmHint: the frame interval is fixed */
    b[2] = 1;                           /* bFormatIndex */
    b[3] = c->frame;
    put32(b + 4, FRAME_INTERVAL);
    put32(b + 18, max);                 /* dwMaxVideoFrameSize */
    put32(b + 22, max + PAYLOAD_HEADER); /* dwMaxPayloadTransferSize: one payload a frame */
    put32(b + 26, CLOCK_HZ);
    b[30] = 3;                          /* bmFramingInfo: frame id and end of frame */
    b[31] = 1;
    b[32] = 1;
    b[33] = 1;
}

enum uvc_reply uvc_setup(struct uvc_ctrl *c, uint8_t type, uint8_t req, uint32_t value, uint32_t index,
                         uint32_t length, void **data, uint32_t *len)
{
    uint8_t intf = (uint8_t)index, entity = (uint8_t)(index >> 8), cs = (uint8_t)(value >> 8);
    uint32_t n = 0;
    if ((type & 0x7f) == 0x21 && intf == 1 && entity == 0 && (cs == 1 || cs == 2)) {
        /* VideoStreaming PROBE (1) and COMMIT (2) */
        if (type & 0x80) {
            switch (req) {
            case 0x81: case 0x82: case 0x83: case 0x87:     /* GET_CUR, MIN, MAX, DEF */
                fill_probe(c, c->tx);
                n = UVC_PROBE_LEN;
                break;
            case 0x85:                                      /* GET_LEN */
                c->tx[0] = UVC_PROBE_LEN;
                c->tx[1] = 0;
                n = 2;
                break;
            case 0x86:                                      /* GET_INFO: GET and SET */
                c->tx[0] = 3;
                n = 1;
                break;
            default:
                goto stall;
            }
            *data = c->tx;
            *len = n < length ? n : length;
            return UVC_REPLY_DATA_IN;
        }
        if (req == 0x01 && length >= 4 && length <= UVC_PROBE_LEN) {    /* SET_CUR */
            c->pending_cs = cs;
            c->pending_len = (uint8_t)length;
            *data = c->rx;
            *len = length;
            return UVC_REPLY_DATA_OUT;
        }
    } else if (type == 0xa1 && intf == 0 && entity == 0 && cs == 2 && req == 0x81) {
        /* VideoControl request error code */
        c->tx[0] = c->last_error;
        c->last_error = 0;
        *data = c->tx;
        *len = length ? 1 : 0;
        return UVC_REPLY_DATA_IN;
    }
stall:
    c->last_error = 6;                  /* invalid control */
    return UVC_REPLY_STALL;
}

int uvc_data_done(struct uvc_ctrl *c)
{
    uint8_t cs = c->pending_cs, frame = c->rx[3];
    c->pending_cs = 0;
    if (!cs)
        return 0;
    c->frame = frame >= 1 && frame <= UVC_FRAME_COUNT ? frame : 1;
    return cs == 2;
}

static const uint8_t pad_byte[1] = {0};

int uvc_pump_load(struct uvc_pump *p, const uint8_t *const *ptr, const uint32_t *len, uint32_t count, uint32_t mp,
                  uint8_t *stage, uint32_t max_size)
{
    uint32_t i, total = 0;
    if (count == 0 || count > UVC_MAX_CHUNKS - 1 || mp <= PAYLOAD_HEADER)
        return 0;
    for (i = 0; i < count; i++) {
        if (len[i] > max_size - total)
            return 0;
        p->ptr[i] = ptr[i];
        p->len[i] = len[i];
        total += len[i];
    }
    if (total == 0)
        return 0;
    p->n = (uint8_t)count;
    /* Keep the last packet short: a payload that fills its last packet
     * exactly gets one zero byte after the JPEG's end marker. */
    if ((total + PAYLOAD_HEADER) % mp == 0) {
        p->ptr[p->n] = pad_byte;
        p->len[p->n] = 1;
        p->n++;
    }
    p->idx = 0;
    p->off = 0;
    p->mp = mp;
    p->stage = stage;
    p->started = 0;
    p->done = 0;
    return 1;
}

int uvc_pump_next(struct uvc_pump *p, const uint8_t **buf, uint32_t *len)
{
    uint32_t fill = 0, left;
    if (p->done)
        return 0;
    if (!p->started) {
        p->stage[0] = PAYLOAD_HEADER;
        p->stage[1] = (uint8_t)(HEADER_EOH | HEADER_EOF | (p->fid & 1));
        fill = PAYLOAD_HEADER;
        p->started = 1;
    }
    while (p->idx < p->n && p->off == p->len[p->idx]) {
        p->idx++;
        p->off = 0;
    }
    /* Whole packets of one chunk go out from where they are. */
    if (fill == 0 && p->idx < p->n && (left = p->len[p->idx] - p->off) >= p->mp) {
        uint32_t n = left - left % p->mp;
        *buf = p->ptr[p->idx] + p->off;
        *len = n;
        p->off += n;
        return 1;
    }
    /* The header, a chunk's tail and the next chunk's head share a packet. */
    while (fill < p->mp && p->idx < p->n) {
        uint32_t n = p->len[p->idx] - p->off, room = p->mp - fill;
        if (n > room)
            n = room;
        copy(p->stage + fill, p->ptr[p->idx] + p->off, n);
        fill += n;
        p->off += n;
        while (p->idx < p->n && p->off == p->len[p->idx]) {
            p->idx++;
            p->off = 0;
        }
    }
    if (fill < p->mp)
        p->done = 1;
    *buf = p->stage;
    *len = fill;
    return 1;
}
