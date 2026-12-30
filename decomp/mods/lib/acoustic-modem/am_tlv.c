/* Payload (TLV) parsing, SPEC section 4: the payload version byte, then
 * key/value fields. Ids, wire types and enum sizes below are wire format;
 * append only, never reorder or reuse. */
#include "am_private.h"

enum am_kind {
    AM_KIND_INT8,
    AM_KIND_INT16,
    AM_KIND_STRING,
    AM_KIND_HALF, /* int8, twice the setting */
    AM_KIND_FILM, /* int8 index into the film table */
    AM_KIND_ENUM, /* int8 index into the field's enum table */
};

struct am_spec {
    uint8_t type;  /* wire type: 0 int8, 1 int16, 2 string */
    uint8_t kind;  /* enum am_kind */
    uint8_t count; /* entries in the film or enum table */
};

#define AM_NONE 0xff

/* Indexed by field id (0..63). */
static const struct am_spec am_fields[64] = {
    /* 0 */ {AM_NONE, 0, 0},
    /* 1 film_simulation */ {0, AM_KIND_FILM, 20},
    /* 2 dynamic_range */ {0, AM_KIND_ENUM, 4},
    /* 3 white_balance */ {0, AM_KIND_ENUM, 14},
    /* 4 wb_kelvin */ {1, AM_KIND_INT16, 0},
    /* 5 white_balance_red */ {0, AM_KIND_INT8, 0},
    /* 6 white_balance_blue */ {0, AM_KIND_INT8, 0},
    /* 7 highlight */ {0, AM_KIND_HALF, 0},
    /* 8 shadow */ {0, AM_KIND_HALF, 0},
    /* 9 color */ {0, AM_KIND_INT8, 0},
    /* 10 sharpness */ {0, AM_KIND_INT8, 0},
    /* 11 high_iso_nr */ {0, AM_KIND_INT8, 0},
    /* 12 clarity */ {0, AM_KIND_INT8, 0},
    /* 13 grain_roughness */ {0, AM_KIND_ENUM, 3},
    /* 14 grain_size */ {0, AM_KIND_ENUM, 2},
    /* 15 color_chrome_effect */ {0, AM_KIND_ENUM, 3},
    /* 16 color_chrome_fx_blue */ {0, AM_KIND_ENUM, 3},
    /* 17 d_range_priority */ {0, AM_KIND_ENUM, 4},
    /* 18 iso */ {1, AM_KIND_INT16, 0},
    /* 19 exposure_compensation_thirds */ {0, AM_KIND_INT8, 0},
    /* 20..28 auto_iso1..3 (base, maximum, min_shutter_denominator) */
    {1, AM_KIND_INT16, 0}, {1, AM_KIND_INT16, 0}, {1, AM_KIND_INT16, 0},
    {1, AM_KIND_INT16, 0}, {1, AM_KIND_INT16, 0}, {1, AM_KIND_INT16, 0},
    {1, AM_KIND_INT16, 0}, {1, AM_KIND_INT16, 0}, {1, AM_KIND_INT16, 0},
    /* 29 photometry */ {0, AM_KIND_ENUM, 6},
    /* 30 halation_strength */ {0, AM_KIND_ENUM, 5},
    /* 31 halation_color */ {0, AM_KIND_ENUM, 3},
    /* 32 halation_size */ {0, AM_KIND_ENUM, 3},
    /* 33 light_leaks */ {0, AM_KIND_ENUM, 3},
    /* 34 light_leaks_color */ {0, AM_KIND_ENUM, 3},
    /* 35 light_leaks_expired */ {0, AM_KIND_ENUM, 2},
    /* 36 film_borders */ {0, AM_KIND_ENUM, 2},
    /* 37 film_borders_style */ {0, AM_KIND_ENUM, 5},
    /* 38 negative */ {0, AM_KIND_ENUM, 2},
    /* 39 date_stamp */ {0, AM_KIND_ENUM, 2},
    /* 40 date_stamp_style */ {0, AM_KIND_ENUM, 3},
    /* 41 date_stamp_format */ {0, AM_KIND_ENUM, 4},
    /* 42 date_stamp_corner */ {0, AM_KIND_ENUM, 2},
    /* 43..47 unassigned */
    {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0},
    /* 48 name */ {2, AM_KIND_STRING, 0},
    /* 49 author */ {2, AM_KIND_STRING, 0},
    /* 50 film_simulation by name */ {2, AM_KIND_STRING, 0},
    /* 51 monochromatic_color */ {2, AM_KIND_STRING, 0},
    /* 52 tone_effects */ {2, AM_KIND_STRING, 0},
    /* 53 description */ {2, AM_KIND_STRING, 0},
    /* 54..63 unassigned */
    {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0},
    {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0}, {AM_NONE, 0, 0},
};

/* One pass over the field list (SPEC 4.7). `out` may be NULL to validate
 * only (`am_tlv_valid`); `count` is then ignored. Returns 0, or -1 when the
 * payload is malformed or would overflow `out`. */
static int am_tlv_walk(const uint8_t *p, unsigned n, struct am_field *out, unsigned cap,
                       unsigned *count)
{
    unsigned i = 1, fields = 0;

    if (!p || n < 1 || p[0] != 0x01) return -1;
    while (i < n) {
        uint8_t key = p[i++];
        unsigned type = key >> 6;
        unsigned id = key & 63u;
        const struct am_spec *spec;
        struct am_field field;
        uint8_t len = 0;
        int32_t value = 0;
        const uint8_t *text = 0;

        if (type == 3) return -1; /* reserved: cannot be skipped */
        if (type == 0) {
            if (i + 1 > n) return -1;
            value = (int8_t)p[i];
            i += 1;
        } else if (type == 1) {
            if (i + 2 > n) return -1;
            value = (int16_t)((uint16_t)p[i] | ((uint16_t)p[i + 1] << 8));
            i += 2;
        } else {
            if (i + 1 > n) return -1;
            len = p[i++];
            if (i + len > n) return -1;
            text = p + i;
            i += len;
        }

        spec = &am_fields[id];
        if (spec->type == AM_NONE || spec->type != type) continue;
        if ((spec->kind == AM_KIND_FILM || spec->kind == AM_KIND_ENUM) &&
            (value < 0 || value >= (int32_t)spec->count))
            return -1;
        if (!out) {
            fields++;
            continue;
        }
        if (fields >= cap) return -1;

        field.id = (uint8_t)id;
        field.type = (uint8_t)type;
        field.value = value;
        field.str = (const char *)text;
        field.len = len;
        out[fields++] = field;
    }
    if (count) *count = fields;
    return 0;
}

int am_payload_fields(const uint8_t *p, unsigned n, struct am_field *out, unsigned cap)
{
    unsigned count = 0;
    if (!out) return -1;
    if (am_tlv_walk(p, n, out, cap, &count) != 0) return -1;
    return (int)count;
}

int am_tlv_valid(const uint8_t *p, unsigned n)
{
    return am_tlv_walk(p, n, 0, 0, 0);
}
