/* Host checks of lib/uvc: descriptor bytes, PROBE/COMMIT, the packetizer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fm_uvc.h"

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

/* A camera's stock high-speed configuration: one still-image interface with
 * bulk OUT 0x01, bulk IN 0x81 and interrupt IN 0x82. */
static const uint8_t stock_hs[] = {
    0x09, 0x02, 0x27, 0x00, 0x01, 0x01, 0x00, 0xc0, 0x19,
    0x09, 0x04, 0x00, 0x00, 0x03, 0x06, 0x01, 0x01, 0x00,
    0x07, 0x05, 0x01, 0x02, 0x00, 0x02, 0x00,
    0x07, 0x05, 0x81, 0x02, 0x00, 0x02, 0x00,
    0x07, 0x05, 0x82, 0x03, 0x20, 0x00, 0x0b,
};
/* The same at SuperSpeed: every endpoint has a companion descriptor. */
static const uint8_t stock_ss[] = {
    0x09, 0x02, 0x39, 0x00, 0x01, 0x01, 0x00, 0xc0, 0x19,
    0x09, 0x04, 0x00, 0x00, 0x03, 0x06, 0x01, 0x01, 0x00,
    0x07, 0x05, 0x01, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0f, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x81, 0x02, 0x00, 0x04, 0x00, 0x06, 0x30, 0x0f, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x82, 0x03, 0x20, 0x00, 0x0b, 0x06, 0x30, 0x00, 0x00, 0x20, 0x00,
};
/* The video function between the configuration header and the endpoint, as the
 * Linux uvcvideo driver accepted it from the prototype (187 bytes), without a
 * name: iFunction (offset 7) and the VideoControl iInterface (offset 16) 0. */
enum { FUNCTION_NAME = 7, CONTROL_NAME = 16, STREAMING_NAME = 8 + 9 + 13 + 18 + 9 + 8 };
static const uint8_t expected_body[] = {
    0x08, 0x0b, 0x00, 0x02, 0x0e, 0x03, 0x00, 0x00, 0x09, 0x04, 0x00, 0x00, 0x00, 0x0e, 0x01, 0x00, 0x00, 0x0d, 0x24,
    0x01, 0x10, 0x01, 0x28, 0x00, 0x00, 0x6c, 0xdc, 0x02, 0x01, 0x01, 0x12, 0x24, 0x02, 0x01, 0x01, 0x02, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x09, 0x24, 0x03, 0x02, 0x01, 0x01, 0x00, 0x01, 0x00,
    0x09, 0x04, 0x01, 0x00, 0x01, 0x0e, 0x02, 0x00, 0x00, 0x0e, 0x24, 0x01, 0x01, 0x79, 0x00, 0x81, 0x00, 0x02, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x0b, 0x24, 0x06, 0x01, 0x03, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x1e, 0x24, 0x07, 0x01,
    0x00, 0x00, 0x04, 0x00, 0x03, 0x40, 0x42, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x10, 0x00, 0x15, 0x16,
    0x05, 0x00, 0x01, 0x15, 0x16, 0x05, 0x00, 0x1e, 0x24, 0x07, 0x02, 0x00, 0x80, 0x02, 0xe0, 0x01, 0x40, 0x42, 0x0f,
    0x00, 0x00, 0x00, 0x80, 0x07, 0x00, 0x00, 0x08, 0x00, 0x15, 0x16, 0x05, 0x00, 0x01, 0x15, 0x16, 0x05, 0x00, 0x1e,
    0x24, 0x07, 0x03, 0x00, 0x40, 0x01, 0xf0, 0x00, 0x40, 0x42, 0x0f, 0x00, 0x00, 0x00, 0xc0, 0x03, 0x00, 0x00, 0x04,
    0x00, 0x15, 0x16, 0x05, 0x00, 0x01, 0x15, 0x16, 0x05, 0x00, 0x06, 0x24, 0x0d, 0x01, 0x01, 0x04,
};

static uint32_t le16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

/* Walk a configuration as a host parser does: every descriptor has a length,
 * they add up to wTotalLength, and the class totals match what follows. */
static void check_walk(const uint8_t *cfg, uint32_t n)
{
    uint32_t o = 0, frames = 0, vc_total = 0, vs_total = 0, vc_at = 0, vs_at = 0, endpoints = 0;
    CHECK(le16(cfg + 2) == n && cfg[1] == 2 && cfg[4] == 2);
    while (o < n) {
        CHECK(cfg[o] >= 2 && o + cfg[o] <= n);
        if (cfg[o + 1] == 0x24 && cfg[o + 2] == 0x01 && !vc_at) {
            vc_at = o;
            vc_total = le16(cfg + o + 5);
        } else if (cfg[o + 1] == 0x24 && cfg[o + 2] == 0x01) {
            vs_at = o;
            vs_total = le16(cfg + o + 4);
            CHECK(cfg[o + 3] == 1);                 /* one format */
        } else if (cfg[o + 1] == 0x24 && cfg[o + 2] == 0x07 && vs_at) {
            const struct uvc_frame_size *size = uvc_frame_size(cfg[o + 3]);
            frames++;
            CHECK(cfg[o + 3] == frames && size);
            CHECK(le16(cfg + o + 5) == size->width && le16(cfg + o + 7) == size->height);
            CHECK(le32(cfg + o + 17) == size->max_bytes);
            CHECK(le32(cfg + o + 13) == size->max_bytes * 240u);
            CHECK(le32(cfg + o + 21) == 333333 && cfg[o + 25] == 1 && le32(cfg + o + 26) == 333333);
        } else if (cfg[o + 1] == 5) {
            endpoints++;
            CHECK(cfg[o + 2] == 0x81 && (cfg[o + 3] & 3) == 2);
            CHECK(vs_at && cfg[vs_at + 6] == cfg[o + 2]);
            CHECK(o == vs_at + vs_total);           /* the class descriptors end where the endpoint starts */
        }
        o += cfg[o];
    }
    CHECK(o == n && frames == UVC_FRAME_COUNT && endpoints == 1);
    CHECK(vc_at && vc_total == 40);
    CHECK(uvc_frame_size(0) == 0 && uvc_frame_size(UVC_FRAME_COUNT + 1) == 0);
}

/* The body with `name` as the video function's name: two bytes differ. */
static void check_body(const uint8_t *body, uint8_t name)
{
    uint32_t i;
    for (i = 0; i < sizeof expected_body; i++)
        CHECK(body[i] == (i == FUNCTION_NAME || i == CONTROL_NAME ? name : expected_body[i]));
    CHECK(body[0] == 8 && body[1] == 0x0b && body[8] == 9 && body[9] == 4 && body[10] == 0);
    CHECK(body[STREAMING_NAME - 8] == 9 && body[STREAMING_NAME - 6] == 1 && body[STREAMING_NAME] == 0);
}

static void check_descriptors(void)
{
    uint8_t cfg[UVC_CONFIG_MAX], dev[UVC_DEVICE_LEN], text[64];
    static const uint8_t stock_dev[UVC_DEVICE_LEN] = {0x12, 0x01, 0x10, 0x02, 0x00, 0x00, 0x00, 0x40, 0xcb,
                                                      0x04, 0xea, 0x02, 0x00, 0x01, 0x01, 0x02, 0x03, 0x01};
    static const char *const parts[] = {"Fujimod ", "X-S10", " Webcam"};
    static const char product[] = "Fujimod X-S10 Webcam";
    uint32_t n = uvc_build_config(stock_hs, sizeof stock_hs, 0, cfg, sizeof cfg), i;

    /* high speed: 9 + 187 + 7 */
    CHECK(n == 203 && sizeof expected_body == 187);
    CHECK(cfg[0] == 9 && cfg[5] == stock_hs[5] && cfg[6] == 0 && cfg[7] == stock_hs[7] && cfg[8] == stock_hs[8]);
    CHECK(!memcmp(cfg + 9, expected_body, sizeof expected_body));
    CHECK(!memcmp(cfg + 9 + sizeof expected_body, stock_hs + 25, 7));
    check_walk(cfg, n);
    /* The video function named by a string index: the interface association
     * and the VideoControl interface carry it, the VideoStreaming interface
     * and every other byte stay. */
    n = uvc_build_config(stock_hs, sizeof stock_hs, 2, cfg, sizeof cfg);
    CHECK(n == 203 && cfg[6] == 0);
    check_body(cfg + 9, 2);
    CHECK(!memcmp(cfg + 9 + sizeof expected_body, stock_hs + 25, 7));
    check_walk(cfg, n);
    /* SuperSpeed: the endpoint brings its companion */
    n = uvc_build_config(stock_ss, sizeof stock_ss, 0, cfg, sizeof cfg);
    CHECK(n == 209);
    CHECK(!memcmp(cfg + 9, expected_body, sizeof expected_body));
    CHECK(!memcmp(cfg + 9 + sizeof expected_body, stock_ss + 31, 13));
    n = uvc_build_config(stock_ss, sizeof stock_ss, 0xff, cfg, sizeof cfg);
    CHECK(n == 209);
    check_body(cfg + 9, 0xff);
    /* refused: no room, not a configuration, no bulk IN endpoint, cut short */
    CHECK(uvc_build_config(stock_hs, sizeof stock_hs, 2, cfg, 202) == 0);
    CHECK(uvc_build_config(stock_hs + 9, sizeof stock_hs - 9, 2, cfg, sizeof cfg) == 0);
    CHECK(uvc_build_config(stock_hs, 25, 2, cfg, sizeof cfg) == 0);
    CHECK(uvc_build_config(stock_hs, 30, 2, cfg, sizeof cfg) == 0);
    for (i = 0; i < sizeof stock_ss; i++)
        (void)uvc_build_config(stock_ss, i, 2, cfg, sizeof cfg);    /* no read past the input (sanitizer) */

    memcpy(dev, stock_dev, sizeof dev);
    uvc_patch_device(dev, 0x1209, 0x0001);
    CHECK(dev[4] == 0xef && dev[5] == 2 && dev[6] == 1);
    CHECK(le16(dev + 8) == 0x1209 && le16(dev + 10) == 0x0001);
    dev[4] = dev[5] = dev[6] = 0;
    dev[8] = stock_dev[8]; dev[9] = stock_dev[9]; dev[10] = stock_dev[10]; dev[11] = stock_dev[11];
    CHECK(!memcmp(dev, stock_dev, sizeof dev));                 /* nothing else changed */

    n = uvc_build_string(parts, 3, text, sizeof text);
    CHECK(n == 2 + 2 * (sizeof product - 1) && text[0] == n && text[1] == 3);
    for (i = 0; i < sizeof product - 1; i++)
        CHECK(text[2 + 2 * i] == (uint8_t)product[i] && text[3 + 2 * i] == 0);
    CHECK(uvc_build_string(parts, 3, text, n - 1) == 0);
    CHECK(uvc_build_string(parts, 0, text, sizeof text) == 2);
}

static void check_control(void)
{
    struct uvc_ctrl c;
    void *d = 0;
    uint32_t l = 0;
    uint8_t *b;

    uvc_ctrl_init(&c);
    /* GET_CUR of PROBE: hosts ask for 26 or 34 bytes */
    CHECK(uvc_setup(&c, 0xa1, 0x81, 0x100, 1, 26, &d, &l) == UVC_REPLY_DATA_IN && l == 26);
    CHECK(uvc_setup(&c, 0xa1, 0x81, 0x100, 1, 34, &d, &l) == UVC_REPLY_DATA_IN && l == 34);
    b = d;
    CHECK(b[0] == 1 && b[2] == 1 && b[3] == 1 && le32(b + 4) == 333333);
    CHECK(le32(b + 18) == 1048576 && le32(b + 22) == 1048578 && le32(b + 26) == 48000000 && b[30] == 3);
    CHECK(uvc_setup(&c, 0xa1, 0x85, 0x100, 1, 2, &d, &l) == UVC_REPLY_DATA_IN && l == 2 && ((uint8_t *)d)[0] == 34);
    CHECK(uvc_setup(&c, 0xa1, 0x86, 0x200, 1, 1, &d, &l) == UVC_REPLY_DATA_IN && l == 1 && ((uint8_t *)d)[0] == 3);
    /* SET_CUR of PROBE picks frame 2 and does not start anything */
    CHECK(uvc_setup(&c, 0x21, 0x01, 0x100, 1, 26, &d, &l) == UVC_REPLY_DATA_OUT && l == 26);
    memset(d, 0, 26);
    ((uint8_t *)d)[2] = 1;
    ((uint8_t *)d)[3] = 2;
    CHECK(uvc_data_done(&c) == 0 && c.frame == 2);
    CHECK(uvc_setup(&c, 0xa1, 0x81, 0x100, 1, 34, &d, &l) == UVC_REPLY_DATA_IN);
    b = d;
    CHECK(b[3] == 2 && le32(b + 18) == 524288 && le32(b + 22) == 524290);
    /* SET_CUR of COMMIT starts at the committed frame; a frame out of range is clamped to 1 */
    CHECK(uvc_setup(&c, 0x21, 0x01, 0x200, 1, 34, &d, &l) == UVC_REPLY_DATA_OUT && l == 34);
    ((uint8_t *)d)[3] = 3;
    CHECK(uvc_data_done(&c) == 1 && c.frame == 3);
    CHECK(uvc_data_done(&c) == 0);                              /* nothing pending */
    CHECK(uvc_setup(&c, 0x21, 0x01, 0x200, 1, 26, &d, &l) == UVC_REPLY_DATA_OUT);
    ((uint8_t *)d)[3] = 9;
    CHECK(uvc_data_done(&c) == 1 && c.frame == 1);
    /* refused: an unknown control, a block that is too long or too short; the error code is kept once */
    CHECK(uvc_setup(&c, 0xa1, 0x81, 0x300, 1, 26, &d, &l) == UVC_REPLY_STALL);
    CHECK(uvc_setup(&c, 0xa1, 0x81, 0x200, 0, 1, &d, &l) == UVC_REPLY_DATA_IN && l == 1 && ((uint8_t *)d)[0] == 6);
    CHECK(uvc_setup(&c, 0xa1, 0x81, 0x200, 0, 1, &d, &l) == UVC_REPLY_DATA_IN && ((uint8_t *)d)[0] == 0);
    CHECK(uvc_setup(&c, 0x21, 0x01, 0x200, 1, 35, &d, &l) == UVC_REPLY_STALL);
    CHECK(uvc_setup(&c, 0x21, 0x01, 0x200, 1, 3, &d, &l) == UVC_REPLY_STALL);
    CHECK(uvc_setup(&c, 0xa1, 0x84, 0x100, 1, 26, &d, &l) == UVC_REPLY_STALL);
    CHECK(uvc_setup(&c, 0x21, 0x01, 0x100, 2, 26, &d, &l) == UVC_REPLY_STALL);
}

enum { CHUNK = 70000, CHUNKS = UVC_MAX_CHUNKS - 1 };
static uint8_t data[CHUNKS][CHUNK], stage[1024], out[CHUNKS * CHUNK + 16], ref[CHUNKS * CHUNK + 16];

/* Send one frame through the packetizer and compare with header + chunks (+ pad). */
static uint32_t pump_frame(const uint32_t *len, uint32_t count, uint32_t mp, uint8_t fid, uint32_t stop_after)
{
    const uint8_t *ptr[CHUNKS], *b;
    struct uvc_pump p;
    uint32_t i, k, l, total = 0, got = 0, reflen = 2, transfers = 0;
    int last_short = 0;

    memset(&p, 0xa5, sizeof p);
    for (i = 0; i < count; i++) {
        for (k = 0; k < len[i]; k++)
            data[i][k] = (uint8_t)rand();
        ptr[i] = data[i];
        total += len[i];
    }
    p.fid = fid;
    CHECK(uvc_pump_load(&p, ptr, len, count, mp, stage, 1u << 20));
    ref[0] = 2;
    ref[1] = (uint8_t)(0x82 | (fid & 1));
    for (i = 0; i < count; i++) {
        memcpy(ref + reflen, data[i], len[i]);
        reflen += len[i];
    }
    if ((total + 2) % mp == 0)
        ref[reflen++] = 0;
    while (transfers < stop_after && uvc_pump_next(&p, &b, &l)) {
        CHECK(!last_short);                         /* nothing follows the short transfer */
        CHECK(l != 0);
        if (l % mp)
            last_short = 1;
        CHECK(b == stage ? l <= mp : l % mp == 0);  /* memory is sent in whole packets only */
        CHECK(got + l <= reflen);
        memcpy(out + got, b, l);
        got += l;
        transfers++;
    }
    CHECK(!memcmp(out, ref, got));
    if (transfers < stop_after) {
        CHECK(last_short && got == reflen);
        CHECK(!uvc_pump_next(&p, &b, &l));
    }
    return transfers;
}

static void check_pump(void)
{
    static const uint32_t packets[] = {64, 512, 1024};
    const uint8_t *ptr[UVC_MAX_CHUNKS];
    uint32_t len[UVC_MAX_CHUNKS], t, i;
    struct uvc_pump p;

    srand(1);
    for (t = 0; t < 4000; t++) {
        uint32_t mp = packets[rand() % 3], count = 1 + (uint32_t)rand() % (t % 5 ? 3 : CHUNKS);
        for (i = 0; i < count; i++)
            /* every seventh frame is made of whole packets, so the pad byte is exercised */
            len[i] = t % 7 == 0 ? (1 + (uint32_t)rand() % 4) * mp - (i == 0 ? 2 : 0)
                                : (uint32_t)rand() % (t % 3 ? 60000 : 3 * mp);
        if (t % 7 && len[0] == 0)
            len[0] = 1;
        pump_frame(len, count, mp, (uint8_t)(t & 1), ~0u);
    }
    /* a host that stops in mid-frame: the frame is dropped and the next one starts clean */
    len[0] = 5000; len[1] = 3; len[2] = 9000;
    CHECK(pump_frame(len, 3, 512, 0, 2) == 2);
    CHECK(pump_frame(len, 3, 512, 1, ~0u) > 2);
    /* one transfer for a frame smaller than a packet; header, chunk tails and heads share packets */
    len[0] = 37;
    CHECK(pump_frame(len, 1, 512, 0, ~0u) == 1);
    len[0] = 1; len[1] = 1; len[2] = 1;
    CHECK(pump_frame(len, 3, 64, 1, ~0u) == 1);
    /* refused: no chunk, too many chunks, an empty frame, a frame above the limit */
    for (i = 0; i < UVC_MAX_CHUNKS; i++) {
        ptr[i] = data[0];
        len[i] = 10;
    }
    CHECK(!uvc_pump_load(&p, ptr, len, 0, 512, stage, 1u << 20));
    CHECK(!uvc_pump_load(&p, ptr, len, UVC_MAX_CHUNKS, 512, stage, 1u << 20));
    CHECK(uvc_pump_load(&p, ptr, len, UVC_MAX_CHUNKS - 1, 512, stage, 1u << 20));
    CHECK(!uvc_pump_load(&p, ptr, len, 2, 512, stage, 19));
    CHECK(uvc_pump_load(&p, ptr, len, 2, 512, stage, 20));
    len[0] = len[1] = 0;
    CHECK(!uvc_pump_load(&p, ptr, len, 2, 512, stage, 1u << 20));
    len[0] = 0xfffffff0u; len[1] = 0x20;
    CHECK(!uvc_pump_load(&p, ptr, len, 2, 512, stage, 1u << 20));     /* no wrap in the total */
}

int main(void)
{
    check_descriptors();
    check_control();
    check_pump();
    puts("uvc host checks ok");
    return 0;
}
