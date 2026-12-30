#include <assert.h>
#include <string.h>
#include "fm_crop_preview.h"

int main(void)
{
    uint32_t pixels[24], original[24], saved[25];
    for (unsigned int i = 0; i < 24; ++i)
        original[i] = i + 1;
    memcpy(pixels, original, sizeof pixels);
    for (unsigned int x = 0; x < 8; x += 2) {
        for (unsigned int w = 2; w <= 8 - x; w += 2) {
            struct FM_crop_preview_plane p = {pixels, 8, 6, {x, 1, w, 4}};
            unsigned int bytes = FM_crop_margin_bytes(p);
            assert(bytes == 2 * (48 - w * 4));
            assert(!FM_crop_mask_margins(p, saved, bytes - 1));
            assert(!memcmp(pixels, original, sizeof pixels));
            saved[bytes / 4] = 0;
            assert(FM_crop_mask_margins(p, saved, bytes));
            assert(!saved[bytes / 4]);
            FM_crop_restore_margins(p, saved);
            assert(!memcmp(pixels, original, sizeof pixels));
            FM_crop_clear_margins(p);
            for (unsigned int i = 0; i < 24; ++i) {
                int inside = i / 4 >= 1 && i / 4 < 5 && (i % 4) * 2 - x < w;
                assert(pixels[i] == (inside ? original[i] : 0x80800000u));
            }
            FM_crop_restore_margins(p, saved);
            assert(!memcmp(pixels, original, sizeof pixels));
        }
    }
    struct FM_crop_preview_plane bad = {pixels, 8, 6, {1, 0, 4, 6}};
    assert(!FM_crop_mask_margins(bad, saved, sizeof saved));
    FM_crop_clear_margins(bad);
    bad.active.left = 6;
    assert(!FM_crop_mask_margins(bad, saved, sizeof saved));
    assert(!memcmp(pixels, original, sizeof pixels));
}
