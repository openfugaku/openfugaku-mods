/* Compact payloads (README "Compact payload"): SPEC vector A's recipe, as
 * tools/recipe-sound/compact.ts packs it, expands to its TLV fields without
 * the author; damaged payloads are refused. */
#include <string.h>

#include "utest.h"

#include "acoustic_modem.h"

/* compactPayload(vector A's recipe), tools/recipe-sound/compact.ts */
static const uint8_t compact_a[] = {
    0x02, 0x1a, 0x2b, 0x22, 0x33, 0x29, 0x00, 0x57, 0x61, 0x74, 0xbc,
    0xdb, 0xb1, 0x59, 0x4c, 0xef, 0x81, 0xdf, 0x30, 0x42, 0xc5, 0x80,
};

static uint8_t tlv[AM_MAX_PAYLOAD];
static struct am_field fields[32];

static long value_of(const struct am_field *f, int count, int id)
{
    for (int i = 0; i < count; i++)
        if (f[i].id == id) return f[i].value;
    return -12345;
}

UTEST(compact, vector_a_expands_to_its_fields)
{
    const int n = am_compact_expand(compact_a, sizeof compact_a, tlv, sizeof tlv);
    ASSERT_GT(n, 0);
    EXPECT_EQ(AM_PAYLOAD_TLV, tlv[0]);
    const int count = am_payload_fields(tlv, (unsigned)n, fields, 32);
    ASSERT_GT(count, 0);
    EXPECT_EQ(48, fields[0].id);
    ASSERT_EQ(13u, fields[0].len);
    EXPECT_EQ(0, memcmp(fields[0].str, "Kodachrome 64", 13));
    static const struct { int id; long value; } want[] = {
        {1, 3}, {2, 1}, {3, 1}, {5, 2}, {6, -5}, {7, 0}, {8, 2}, {9, 2}, {10, 1}, {11, -2},
        {13, 0}, {15, 0}, {19, -1}, {18, -1}, {20, 200}, {21, 3200}, {22, 60},
    };
    for (unsigned k = 0; k < sizeof want / sizeof want[0]; ++k)
        EXPECT_EQ(want[k].value, value_of(fields, count, want[k].id));
    EXPECT_EQ(-12345, value_of(fields, count, 49)); /* no author */
    EXPECT_EQ(1 + 17, count);
}

UTEST(compact, damaged_payloads_are_refused)
{
    uint8_t bad[sizeof compact_a];
    EXPECT_EQ(-1, am_compact_expand(compact_a, 5, tlv, sizeof tlv)); /* cut in the core */
    EXPECT_EQ(-1, am_compact_expand(compact_a, sizeof compact_a, tlv, 20)); /* no room */
    memcpy(bad, compact_a, sizeof bad);
    bad[0] = AM_PAYLOAD_TLV;
    EXPECT_EQ(-1, am_compact_expand(bad, sizeof bad, tlv, sizeof tlv));
    memcpy(bad, compact_a, sizeof bad);
    bad[1] = 0xff; /* film 31: outside the table */
    EXPECT_EQ(-1, am_compact_expand(bad, sizeof bad, tlv, sizeof tlv));
}

UTEST_MAIN();
