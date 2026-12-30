#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "x70_makernote_short.h"

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void put_entry(uint8_t *buf, uint32_t idx, uint16_t tag, uint16_t type,
                      uint32_t count, uint32_t value)
{
    uint8_t *e = buf + 2u + idx * 12u;
    put_le16(e, tag);
    put_le16(e + 2u, type);
    put_le32(e + 4u, count);
    put_le32(e + 8u, value);
}

int main(void)
{
    uint8_t ifd[64];
    unsigned int long_val = 0u;

    memset(ifd, 0, sizeof(ifd));
    assert(x70_makernote_short_value(NULL, 16, 0x1401u) == -1);
    assert(x70_makernote_short_value(ifd, 1, 0x1401u) == -1);
    assert(x70_makernote_long_value(ifd, 16, 0x1f03u, &long_val) == 0);

    put_le16(ifd, 513u);
    assert(x70_makernote_short_value(ifd, (int)sizeof(ifd), 0x1401u) == -1);

    put_le16(ifd, 3u);
    put_entry(ifd, 0u, 0x1401u, X70_MAKERNOTE_SHORT, 1u, 0x0400u);
    put_entry(ifd, 1u, 0x1f05u, X70_MAKERNOTE_SHORT, 1u, 0x1021u);
    put_entry(ifd, 2u, 0x1f03u, X70_MAKERNOTE_LONG, 1u, 0x12345678u);

    /* Truncated span rejects entries past result. */
    assert(x70_makernote_short_value(ifd, 2 + 2 * 12, 0x1f05u) == -1);
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, 0x1401u) == 0x0400);
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, 0x1f05u) == 0x1021);
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, 0x1f99u) == -1);

    /* Wrong type or count rejects. */
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, 0x1f03u) == -1);
    put_entry(ifd, 1u, 0x1f05u, X70_MAKERNOTE_SHORT, 2u, 0x1021u);
    assert(x70_makernote_short_value(ifd, 2 + 3 * 12, 0x1f05u) == -1);

    /* Count-1 LONG value and NULL out check. */
    assert(x70_makernote_long_value(ifd, 2 + 3 * 12, 0x1f03u, &long_val) == 1);
    assert(long_val == 0x12345678u);
    assert(x70_makernote_long_value(ifd, 2 + 3 * 12, 0x1f03u, NULL) == 0);
    assert(x70_makernote_long_value(ifd, 2 + 3 * 12, 0x1401u, &long_val) == 0);

    return 0;
}
