/* Compact recipe payloads (README "Compact payload", SONG.md "Bits"): the
 * song's bit layout, carried by a frame as payload version 2 and by a song's
 * melody, turned back into the SPEC 4 TLV payload every reader takes. */
#include <string.h>

#include "acoustic_modem.h"

/* Base 45 bits, 7 presence flags, the present optional fields, the name. */
static const uint8_t optional_width[6] = {4, 2, 1, 7, 5, 2};

/* ISO table of the compact ISO fields: index 0 is auto (-1). */
static const uint16_t iso_values[] = {
    0, 80, 100, 125, 160, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600,
    2000, 2500, 3200, 4000, 5000, 6400, 8000, 10000, 12800, 25600, 51200,
};
/* Slowest shutter of an auto-ISO set, as its denominator. */
static const uint16_t shutter_values[] = {
    4, 5, 6, 8, 10, 13, 15, 20, 25, 30, 40, 50, 60, 80, 100, 125, 160, 200, 250, 320, 400, 500,
};

struct bit_reader {
    const uint8_t *bytes;
    unsigned at, count;
};

/* `width` bits MSB first; -1 past the end. */
static int take(struct bit_reader *b, unsigned width)
{
    unsigned v = 0;
    if (b->at + width > b->count) return -1;
    for (unsigned i = 0; i < width; ++i, ++b->at)
        v = (v << 1) | ((b->bytes[b->at >> 3] >> (7u - (b->at & 7u))) & 1u);
    return (int)v;
}

static int put(uint8_t *out, unsigned cap, unsigned *n, uint8_t byte)
{
    if (*n >= cap) return -1;
    out[(*n)++] = byte;
    return 0;
}

static char name_char(unsigned v)
{
    if (v == 0) return ' ';
    if (v <= 26) return (char)('A' + v - 1);
    if (v <= 52) return (char)('a' + v - 27);
    if (v <= 62) return (char)('0' + v - 53);
    return '-';
}

int am_compact_core(const uint8_t *bytes, unsigned count, uint8_t *out, unsigned cap,
                    unsigned *n)
{
    static const struct { uint8_t key, width, max; int8_t bias; } base[] = {
        {0x01, 5, 19, 0},  /* film_simulation */
        {0x02, 2, 3, 0},   /* dynamic_range */
        {0x03, 4, 13, 0},  /* white_balance */
        {0x05, 5, 18, -9}, /* white_balance_red */
        {0x06, 5, 18, -9}, /* white_balance_blue */
        {0x07, 4, 12, -4}, /* highlight, wire (half steps) */
        {0x08, 4, 12, -4}, /* shadow */
        {0x09, 4, 8, -4},  /* color */
        {0x0a, 4, 8, -4},  /* sharpness */
        {0x0b, 4, 8, -4},  /* high_iso_nr */
        {0x0d, 2, 2, 0},   /* grain_roughness */
        {0x0f, 2, 2, 0},   /* color_chrome_effect */
    };
    static const struct { uint8_t key; uint8_t max; int8_t bias; } extra[] = {
        {0x0c, 10, -5},  /* clarity */
        {0x10, 2, 0},    /* color_chrome_fx_blue */
        {0x0e, 1, 0},    /* grain_size */
        {0x44, 75, 0},   /* wb_kelvin: 2500 + 100 v, int16 */
        {0x13, 31, -15}, /* exposure_compensation_thirds */
        {0x11, 3, 0},    /* d_range_priority */
    };
    struct bit_reader b = {bytes, 0, count};
    uint8_t values[sizeof base / sizeof base[0]];
    uint8_t flags[7];
    int v;

    for (unsigned k = 0; k < sizeof base / sizeof base[0]; ++k) {
        if ((v = take(&b, base[k].width)) < 0 || v > base[k].max) return -1;
        values[k] = (uint8_t)v;
    }
    for (unsigned k = 0; k < 7; ++k) {
        if ((v = take(&b, 1)) < 0) return -1;
        flags[k] = (uint8_t)v;
    }
    /* The name first, as the song's payload always had it. */
    {
        struct bit_reader skip = b;
        for (unsigned k = 0; k < 6; ++k)
            if (flags[k] && take(&skip, optional_width[k]) < 0) return -1;
        if (flags[6]) {
            const int chars = take(&skip, 4);
            if (chars < 0 || put(out, cap, n, 0xb0) || put(out, cap, n, (uint8_t)(chars + 1))) return -1;
            for (int i = 0; i <= chars; ++i) {
                if ((v = take(&skip, 6)) < 0 || put(out, cap, n, (uint8_t)name_char((unsigned)v))) return -1;
            }
        }
    }
    for (unsigned k = 0; k < sizeof base / sizeof base[0]; ++k)
        if (put(out, cap, n, base[k].key) ||
            put(out, cap, n, (uint8_t)(int8_t)((int)values[k] + base[k].bias))) return -1;
    for (unsigned k = 0; k < 6; ++k) {
        if (!flags[k]) continue;
        if ((v = take(&b, optional_width[k])) < 0 || v > extra[k].max) return -1;
        if (put(out, cap, n, extra[k].key)) return -1;
        if (extra[k].key == 0x44) {
            const unsigned kelvin = 2500u + 100u * (unsigned)v;
            if (put(out, cap, n, (uint8_t)kelvin) || put(out, cap, n, (uint8_t)(kelvin >> 8))) return -1;
        } else if (put(out, cap, n, (uint8_t)(int8_t)(v + extra[k].bias))) {
            return -1;
        }
    }
    if (flags[6]) {
        const int chars = take(&b, 4);
        if (chars < 0) return -1;
        b.at += 6u * (unsigned)(chars + 1);
        if (b.at > count) return -1;
    }
    return (int)b.at;
}

static int put16(uint8_t *out, unsigned cap, unsigned *n, uint8_t key, int value)
{
    return put(out, cap, n, key) || put(out, cap, n, (uint8_t)value) ||
           put(out, cap, n, (uint8_t)((unsigned)value >> 8));
}

int am_compact_expand(const uint8_t *in, unsigned len, uint8_t *out, unsigned cap)
{
    unsigned n = 0;
    int used, v;
    if (!in || len < 1 || in[0] != AM_PAYLOAD_COMPACT || put(out, cap, &n, AM_PAYLOAD_TLV)) return -1;
    used = am_compact_core(in + 1, 8u * (len - 1u), out, cap, &n);
    if (used < 0) return -1;
    {
        struct bit_reader b = {in + 1, (unsigned)used, 8u * (len - 1u)};
        /* ISO: auto or a table value. */
        if ((v = take(&b, 1)) < 0) return -1;
        if (v) {
            if ((v = take(&b, 5)) < 0 || v >= (int)(sizeof iso_values / sizeof iso_values[0])) return -1;
            if (put16(out, cap, &n, 0x52, v ? iso_values[v] : -1)) return -1;
        }
        /* Auto-ISO sets 1..3: base, maximum, slowest shutter. */
        int sets[3];
        for (unsigned k = 0; k < 3; ++k)
            if ((sets[k] = take(&b, 1)) < 0) return -1;
        for (unsigned k = 0; k < 3; ++k) {
            if (!sets[k]) continue;
            const int base = take(&b, 5), maximum = take(&b, 5), shutter = take(&b, 5);
            if (base < 1 || maximum < 1 || shutter < 0 ||
                base >= (int)(sizeof iso_values / sizeof iso_values[0]) ||
                maximum >= (int)(sizeof iso_values / sizeof iso_values[0]) ||
                shutter >= (int)(sizeof shutter_values / sizeof shutter_values[0])) return -1;
            const uint8_t key = (uint8_t)(0x40u | (20u + 3u * k));
            if (put16(out, cap, &n, key, iso_values[base]) ||
                put16(out, cap, &n, (uint8_t)(key + 1u), iso_values[maximum]) ||
                put16(out, cap, &n, (uint8_t)(key + 2u), shutter_values[shutter])) return -1;
        }
        /* The rest: SPEC 4 fields as they are, from the next whole byte. */
        const unsigned tail = 1u + (b.at + 7u) / 8u;
        if (tail > len) return -1;
        if (len - tail > cap - n) return -1;
        memcpy(out + n, in + tail, len - tail);
        n += len - tail;
    }
    return (int)n;
}
