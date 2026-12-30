#include "osd_rle.h"

#include <assert.h>

/* Each run is alpha, blue, green, red, then length minus one. */
int main(void)
{
    static const unsigned int palette[2] = {0x11223344u, 0x55667788u};
    const unsigned int border = 0xaabbccddu;
    static const unsigned char two[2] = {0, 1};
    static const unsigned char same[2] = {0, 0};
    unsigned char out[5 * 8];

    /* Two border pixels, the source scaled 2x, four more border pixels. */
    const struct osd_rle_row row = {10, 2, 4, border};
    assert(osd_rle_encode_row(out, sizeof out, two, 2, palette, &row) == 4 * OSD_RLE_RUN_BYTES);
    assert(out[0] == 0xddu && out[1] == 0xccu && out[2] == 0xbbu && out[3] == 0xaau);
    assert(out[4] == 1);
    assert(out[5] == 0x44u && out[6] == 0x33u && out[7] == 0x22u && out[8] == 0x11u);
    assert(out[9] == 1);
    assert(out[10] == 0x88u && out[11] == 0x77u && out[12] == 0x66u && out[13] == 0x55u);
    assert(out[14] == 1);
    assert(out[15] == 0xddu && out[19] == 3);

    /* Runs that would not fit the caller's capacity return zero. */
    assert(osd_rle_encode_row(out, OSD_RLE_RUN_BYTES, two, 2, palette, &row) == 0);

    /* Equal neighbors merge into one run, except at OSD_RLE_MAX_RUN. */
    assert(osd_rle_encode_row(out, sizeof out, same, 2, palette, &row) == 3 * OSD_RLE_RUN_BYTES);
    assert(out[4] == 1 && out[9] == 3 && out[14] == 3);

    /* The fixed variant ends runs where the source pixel changes, so its run
     * lengths depend only on the source width and the row, never the colors. */
    assert(osd_rle_encode_row_fixed(out, sizeof out, same, 2, palette, &row) == 4 * OSD_RLE_RUN_BYTES);
    assert(out[4] == 1 && out[9] == 1 && out[14] == 1 && out[19] == 3);

    /* A full border row splits at 256 pixels. */
    const struct osd_rle_row blank = {300, 0, 0, border};
    assert(osd_rle_encode_row(out, sizeof out, two, 2, palette, &blank) == 2 * OSD_RLE_RUN_BYTES);
    assert(out[4] == 255 && out[9] == 43);
    /* Overlay: a 10-pixel transparent row with an opaque run at 4..6. */
    {
        static const unsigned char row10[] = {0, 0, 0, 0, 3, 0xff, 1, 2, 3, 2, 0, 0, 0, 0, 2};
        const struct osd_rle_span spans[2] = {{1, 3, 0xc0ffffffu}, {5, 8, 0x80000000u}};
        unsigned char edited[5 * 8];
        unsigned int n = osd_rle_overlay_row(edited, sizeof edited, row10, sizeof row10, 10, spans, 2, 0);
        /* 0 | 1..2 white | 3 | 4 opaque | 5..7 black | 8..9 */
        assert(n == 6 * OSD_RLE_RUN_BYTES);
        assert(edited[4] == 0 && edited[5] == 0xff && edited[9] == 1 && edited[14] == 0);
        assert(edited[15] == 0xff && edited[19] == 0 && edited[20] == 0x00 && edited[23] == 0x80);
        assert(edited[24] == 2 && edited[29] == 1);
        /* Under: the opaque pixels 5..6 keep their color; only pixel 7 is painted. */
        n = osd_rle_overlay_row(edited, sizeof edited, row10, sizeof row10, 10, spans, 2, 1);
        assert(n == 6 * OSD_RLE_RUN_BYTES);
        assert(edited[15] == 0xff && edited[19] == 2 && edited[23] == 0x80 && edited[24] == 0);
        /* Malformed width, unsorted spans and a short buffer refuse. */
        assert(osd_rle_overlay_row(edited, sizeof edited, row10, sizeof row10, 11, spans, 2, 0) == 0);
        const struct osd_rle_span backwards[2] = {{5, 8, 1}, {1, 3, 1}};
        assert(osd_rle_overlay_row(edited, sizeof edited, row10, sizeof row10, 10, backwards, 2, 0) == 0);
        assert(osd_rle_overlay_row(edited, 10, row10, sizeof row10, 10, spans, 2, 0) == 0);
    }
    return 0;
}
