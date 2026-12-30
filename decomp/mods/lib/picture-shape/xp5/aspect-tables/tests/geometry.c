/* The rules reproduce the sizes and records stock ships for its own ratios. */
#include <assert.h>
#include <string.h>

#include "fm_xp5_aspect_geometry.h"

static const unsigned short r4_3[2] = {4, 3}, r3_2[2] = {3, 2}, r16_9[2] = {16, 9},
                            r1_1[2] = {1, 1}, r5_4[2] = {5, 4}, r7_6[2] = {7, 6},
                            r65_24[2] = {65, 24}, scope[2] = {239, 100}, tall[2] = {9, 16};

static void codes(void)
{
    const unsigned short wide[2] = {17, 6}, doubled[2] = {200, 100}, none[2] = {0, 0};
    assert(FM_Xp5Aspect_native(r4_3) == 0 && FM_Xp5Aspect_native(r3_2) == 1);
    assert(FM_Xp5Aspect_native(r16_9) == 2 && FM_Xp5Aspect_native(r1_1) == 3);
    assert(FM_Xp5Aspect_native(r5_4) == 5);
    assert(FM_Xp5Aspect_native(r7_6) == -1 && FM_Xp5Aspect_native(none) == -1);
    assert(FM_Xp5Aspect_code(r7_6) == 6 && FM_Xp5Aspect_code(r65_24) == 4);
    assert(FM_Xp5Aspect_code(r16_9) == 2 && FM_Xp5Aspect_code(doubled) == 4);
    assert(FM_Xp5Aspect_enclosing(r65_24) == 2 && FM_Xp5Aspect_enclosing(wide) == 2);
    assert(FM_Xp5Aspect_enclosing(r7_6) == 5 && FM_Xp5Aspect_enclosing(tall) == 3);
}

static void crop(const unsigned short ratio[2], uint32_t width, uint32_t height,
                 uint32_t expected_width, uint32_t expected_height)
{
    const uint32_t base[2] = {width, height};
    uint32_t out[2];
    FM_Xp5Aspect_crop(ratio, base, out);
    assert(out[0] == expected_width && out[1] == expected_height);
}

static void crops(void)
{
    /* Stock's own L, M, S and fourth-row sizes. */
    crop(r4_3, 7728, 5152, 6864, 5152);
    crop(r16_9, 7728, 5152, 7728, 4344);
    crop(r1_1, 7728, 5152, 5152, 5152);
    crop(r5_4, 7728, 5152, 6432, 5152);
    crop(r4_3, 5472, 3648, 4864, 3648);
    crop(r16_9, 5472, 3648, 5472, 3080);
    crop(r4_3, 3888, 2592, 3456, 2592);
    crop(r16_9, 3888, 2592, 3888, 2184);
    crop(r5_4, 6000, 4000, 4992, 4000);
    crop(r16_9, 6000, 4000, 6000, 3376);
    /* Added ratios. */
    crop(r7_6, 7728, 5152, 6000, 5152);
    crop(r65_24, 7728, 5152, 7728, 2856);
    crop(scope, 7728, 5152, 7728, 3232);
    crop(tall, 7728, 5152, 2896, 5152);
}

static void view(const unsigned short ratio[2], const uint32_t (*frame)[14],
                 const uint32_t (*expected)[14])
{
    uint32_t out[14];
    FM_Xp5Aspect_view(ratio, *frame, out);
    assert(!memcmp(out, *expected, sizeof out));
}

static void views(void)
{
    static const uint32_t lcd_16_9[14] = {720, 480, 720, 480, 0, 0, 38, 38, 0, 0, 720, 404, 0, 38};
    static const uint32_t lcd_65_24[14] = {720, 480, 720, 480, 0, 0, 107, 108, 0, 0, 720, 265, 0, 107};
    static const uint32_t evf_16_9[14] = {1024, 768, 1024, 682, 0, 43, 53, 53, 0, 0, 1024, 576, 0, 96};
    static const uint32_t evf_65_24[14] = {1024, 768, 1024, 682, 0, 43, 152, 152, 0, 0, 1024, 378, 0, 195};
    static const uint32_t lcd_5_4[14] = {720, 480, 720, 480, 0, 0, 0, 0, 60, 60, 600, 480, 60, 0};
    static const uint32_t lcd_7_6[14] = {720, 480, 720, 480, 0, 0, 0, 0, 80, 80, 560, 480, 80, 0};
    view(r65_24, &lcd_16_9, &lcd_65_24);
    view(r65_24, &evf_16_9, &evf_65_24);
    view(r7_6, &lcd_5_4, &lcd_7_6);
}

int main(void)
{
    const unsigned short *ratio = FM_Xp5Aspect_ratioForCode(FM_STOCK_ASPECT_65_24);
    assert(ratio && ratio[0] == 65 && ratio[1] == 24);
    assert(!FM_Xp5Aspect_ratioForCode(FM_STOCK_ASPECT_7_6 + 1));
    codes();
    crops();
    views();
    return 0;
}
