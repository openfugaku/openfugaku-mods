/* Payload (TLV) parsing, SPEC section 4: the two SPEC example payloads, the
 * skip and fail rules, and the enum range checks. */
#include <string.h>

#include "utest.h"

#include "acoustic_modem.h"

static const uint8_t vector_a[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0xb1, 0x0c, 0x50, 0x68, 0x6f, 0x74, 0x6f, 0x67, 0x72, 0x61, 0x70, 0x68, 0x65, 0x72, 0x01, 0x03,
    0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02, 0x0a, 0x01,
    0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00, 0x13, 0xff,
};

static const uint8_t vector_b[] = {
    0x01, 0xb0, 0x0d, 0x4b, 0x6f, 0x64, 0x61, 0x63, 0x68, 0x72, 0x6f, 0x6d, 0x65, 0x20, 0x36, 0x34,
    0x01, 0x03, 0x02, 0x01, 0x03, 0x01, 0x05, 0x02, 0x06, 0xfb, 0x07, 0x00, 0x08, 0x02, 0x09, 0x02,
    0x0a, 0x01, 0x0b, 0xfe, 0x52, 0xff, 0xff, 0x54, 0xc8, 0x00, 0x55, 0x80, 0x0c, 0x56, 0x3c, 0x00,
    0x13, 0xff,
};

static struct am_field fields[32];

static int find(const struct am_field *f, int count, int id)
{
    int i;
    for (i = 0; i < count; i++)
        if (f[i].id == id) return i;
    return -1;
}

UTEST(tlv, vector_a_fields)
{
    int count = am_payload_fields(vector_a, sizeof vector_a, fields, 32);
    int at;
    ASSERT_EQ(17, count);
    EXPECT_EQ(48, fields[0].id);
    EXPECT_EQ(2, fields[0].type);
    EXPECT_EQ(13, fields[0].len);
    EXPECT_EQ(0, memcmp(fields[0].str, "Kodachrome 64", 13));
    EXPECT_EQ(49, fields[1].id);
    EXPECT_EQ(12, fields[1].len);
    EXPECT_EQ(0, memcmp(fields[1].str, "Photographer", 12));

    at = find(fields, count, 1);
    ASSERT_GE(at, 0);
    EXPECT_EQ(0, fields[at].type);
    EXPECT_EQ(3, fields[at].value); /* Classic Chrome */
    at = find(fields, count, 2);
    ASSERT_GE(at, 0);
    EXPECT_EQ(1, fields[at].value); /* dr200 */
    at = find(fields, count, 3);
    ASSERT_GE(at, 0);
    EXPECT_EQ(1, fields[at].value); /* daylight */
    at = find(fields, count, 5);
    ASSERT_GE(at, 0);
    EXPECT_EQ(2, fields[at].value);
    at = find(fields, count, 6);
    ASSERT_GE(at, 0);
    EXPECT_EQ(-5, fields[at].value);
    at = find(fields, count, 7);
    ASSERT_GE(at, 0);
    EXPECT_EQ(0, fields[at].value); /* highlight 0 */
    at = find(fields, count, 8);
    ASSERT_GE(at, 0);
    EXPECT_EQ(2, fields[at].value); /* shadow 1, wire value 2 */
    at = find(fields, count, 9);
    ASSERT_GE(at, 0);
    EXPECT_EQ(2, fields[at].value);
    at = find(fields, count, 10);
    ASSERT_GE(at, 0);
    EXPECT_EQ(1, fields[at].value);
    at = find(fields, count, 11);
    ASSERT_GE(at, 0);
    EXPECT_EQ(-2, fields[at].value);
    at = find(fields, count, 18);
    ASSERT_GE(at, 0);
    EXPECT_EQ(1, fields[at].type);
    EXPECT_EQ(-1, fields[at].value); /* iso sentinel */
    at = find(fields, count, 20);
    ASSERT_GE(at, 0);
    EXPECT_EQ(200, fields[at].value);
    at = find(fields, count, 21);
    ASSERT_GE(at, 0);
    EXPECT_EQ(3200, fields[at].value);
    at = find(fields, count, 22);
    ASSERT_GE(at, 0);
    EXPECT_EQ(60, fields[at].value);
    at = find(fields, count, 19);
    ASSERT_GE(at, 0);
    EXPECT_EQ(-1, fields[at].value);
}

UTEST(tlv, vector_b_has_no_author)
{
    int count = am_payload_fields(vector_b, sizeof vector_b, fields, 32);
    ASSERT_EQ(16, count);
    EXPECT_EQ(-1, find(fields, count, 49));
    EXPECT_EQ(0, find(fields, count, 48));
    EXPECT_EQ(0, memcmp(fields[0].str, "Kodachrome 64", 13));
}

UTEST(tlv, string_is_a_pointer_into_the_payload)
{
    int count = am_payload_fields(vector_a, sizeof vector_a, fields, 32);
    ASSERT_EQ(17, count);
    EXPECT_TRUE((const uint8_t *)fields[0].str > vector_a);
    EXPECT_TRUE((const uint8_t *)fields[0].str < vector_a + sizeof vector_a);
    EXPECT_EQ(0xb0, ((const uint8_t *)fields[0].str)[-2]); /* key byte before the length */
}

UTEST(tlv, rejects_a_missing_or_unknown_version)
{
    uint8_t bad[4] = {0x02, 0x01, 0x03};
    EXPECT_EQ(-1, am_payload_fields(bad, 3, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(vector_a, 0, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(NULL, 4, fields, 32));
}

UTEST(tlv, rejects_the_reserved_field_type)
{
    uint8_t bad[4] = {0x01, 0xc1, 0x00}; /* type 3, id 1 */
    EXPECT_EQ(-1, am_payload_fields(bad, 3, fields, 32));
}

UTEST(tlv, rejects_a_field_past_the_end)
{
    uint8_t short_int[2] = {0x01, 0x01};
    uint8_t short_string[3] = {0x01, 0xb0, 0x05};
    uint8_t short_int16[3] = {0x01, 0x52, 0x01};
    EXPECT_EQ(-1, am_payload_fields(short_int, 2, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(short_string, 3, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(short_int16, 3, fields, 32));
}

UTEST(tlv, rejects_out_of_range_film_and_enum)
{
    uint8_t film[3] = {0x01, 0x01, 20};  /* film index 20 does not exist */
    uint8_t dr[3] = {0x01, 0x02, 4};     /* dynamic_range has 4 entries, 0..3 */
    uint8_t wb[3] = {0x01, 0x03, 14};    /* white_balance has 14 entries */
    uint8_t photometry[3] = {0x01, 0x1d, 6}; /* photometry has 6 entries */
    uint8_t ok[3] = {0x01, 0x01, 19};    /* the last film */
    EXPECT_EQ(-1, am_payload_fields(film, 3, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(dr, 3, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(wb, 3, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(photometry, 3, fields, 32));
    EXPECT_EQ(1, am_payload_fields(ok, 3, fields, 32));
    EXPECT_EQ(19, fields[0].value);
}

UTEST(tlv, skips_unassigned_ids_and_other_wire_types)
{
    /* unassigned id 63 as int8, id 43 as int16, then a real field */
    uint8_t payload[] = {0x01, 0x3f, 0x07, 0x6b, 0x01, 0x02, 0x01, 0x03};
    int count = am_payload_fields(payload, sizeof payload, fields, 32);
    ASSERT_EQ(1, count);
    EXPECT_EQ(1, fields[0].id); /* the film field after the two skipped ones */
    EXPECT_EQ(3, fields[0].value);

    /* id 1 (int8 film) sent as a string is skipped, not a failure */
    {
        uint8_t odd[] = {0x01, 0x81, 0x02, 'h', 'i'};
        EXPECT_EQ(0, am_payload_fields(odd, sizeof odd, fields, 32));
    }
    /* id 5 sent as int16 is skipped, not a failure */
    {
        uint8_t odd16[] = {0x01, 0x45, 0x02, 0x00};
        EXPECT_EQ(0, am_payload_fields(odd16, sizeof odd16, fields, 32));
    }
}

UTEST(tlv, capacity_and_empty_payloads)
{
    uint8_t version_only[1] = {0x01};
    EXPECT_EQ(0, am_payload_fields(version_only, 1, fields, 32));
    EXPECT_EQ(-1, am_payload_fields(vector_a, sizeof vector_a, fields, 4));
    EXPECT_EQ(-1, am_payload_fields(vector_a, sizeof vector_a, fields, 16));
    EXPECT_EQ(17, am_payload_fields(vector_a, sizeof vector_a, fields, 17));
}

UTEST(tlv, every_field_id_is_reachable)
{
    /* One field of each assigned id carries its declared wire type: the parser
       must never reject a well-formed field. */
    static const uint8_t ids[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
                                  18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
                                  33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 48, 49, 50, 51, 52, 53};
    static const uint8_t types[] = {0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                    1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0,
                                    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 2, 2};
    unsigned i;
    ASSERT_EQ(sizeof ids, sizeof types);
    for (i = 0; i < sizeof ids; i++) {
        uint8_t payload[8];
        unsigned n = 0;
        payload[n++] = 0x01;
        payload[n++] = (uint8_t)(ids[i] | (types[i] << 6));
        if (types[i] == 0) payload[n++] = 0;
        else if (types[i] == 1) {
            payload[n++] = 0;
            payload[n++] = 0;
        } else {
            payload[n++] = 3;
            payload[n++] = 'a';
            payload[n++] = 'b';
            payload[n++] = 'c';
        }
        EXPECT_EQ_MSG(1, am_payload_fields(payload, n, fields, 32), "field id must parse");
        EXPECT_EQ(ids[i], fields[0].id);
        EXPECT_EQ(types[i], fields[0].type);
    }
}

UTEST_MAIN()
