#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "capture.h"
#include "fm_tone_presets.h"

enum { WIDTH = 128, HEIGHT = 96, STRIDE = WIDTH * 2 + 16 };

static void check_flash(void)
{
    /* Reference gray pairs at black, fade-in, peak cast, cutoff and white. */
    static const unsigned int samples[][5] = {
        {0, 128, 128, 128, 128}, {4, 128, 127, 128, 128},
        {8, 127, 127, 127, 126}, {32, 126, 125, 126, 124},
        {96, 128, 128, 128, 128}, {255, 128, 128, 128, 128},
    };
    for (int strong = 0; strong < 2; ++strong) {
        struct x70_tone_tables tables;
        assert(FM_Tone_prepare((FM_ToneLook){0, 0, 7 + strong}, 0, WIDTH, HEIGHT, &tables));
        for (size_t i = 0; i < sizeof samples / sizeof samples[0]; ++i) {
            unsigned int y = samples[i][0];
            unsigned int word = 0x80800000u | y * 257;
            x70_tone_pairs(&tables, &word, 1);
            assert((word & 65535u) == y * 257);
            assert((word >> 16 & 255u) == samples[i][1 + 2 * strong]);
            assert((word >> 24) == samples[i][2 + 2 * strong]);
        }
        for (unsigned int sum = 0; sum < 511; ++sum) {
            unsigned int c = tables.chroma[sum / 2];
            int scale = tables.sums[sum].scale;
            assert(tables.sums[sum].cb == 128 - 128 * scale + 256 * (int)(c >> 16 & 255u));
            assert(tables.sums[sum].cr == 128 - 128 * scale + 256 * (int)(c >> 24));
        }
    }
}

static void check_bands(int v, int r, int split)
{
    const FM_StillPass *pass = &FM_Tone_pass;
    FM_StillShot shot = {.output = FM_STILL_JPEG, .origin = FM_STILL_CAPTURE, .drive = FM_STILL_SINGLE};
    const FM_StillDescription desc = {WIDTH, HEIGHT, {8, 7, 112, 78}, 4096, {0, 0, WIDTH, HEIGHT}};
    FM_Tone_vignette = v;
    FM_Tone_rolloff = r;
    FM_Tone_split = split;
    if (!(v || r || split) || split >= FM_TONE_PRESETS) {
        assert(!pass->active(NULL, &shot));
        return;
    }
    assert(pass->active(NULL, &shot));
    assert(!pass->active(NULL, &(FM_StillShot){.output = FM_STILL_HEIF}));
    assert(!pass->active(NULL, &(FM_StillShot){.origin = FM_STILL_RAW_CONVERSION}));
    assert(!pass->active(NULL, &(FM_StillShot){.drive = FM_STILL_CONTINUOUS}));

    _Alignas(4) unsigned char expected[HEIGHT][STRIDE], actual[HEIGHT][STRIDE];
    for (unsigned int y = 0; y < HEIGHT; ++y)
        for (unsigned int x = 0; x < STRIDE; ++x)
            expected[y][x] = (unsigned char)(x * 7 + y * 13);
    memcpy(actual, expected, sizeof actual);
    struct x70_tone_tables reference;
    assert(FM_Tone_prepare((FM_ToneLook){v, r, split}, 0, 112, 78, &reference));
    x70_tone_rows(&reference, &expected[7][16], 56, 78, STRIDE, 0);
    assert(memcmp(actual, expected, sizeof actual));

    void *state = calloc(1, pass->state_bytes);
    size_t bytes = pass->scratch[0].bytes;
    assert(state && pass->prepare(NULL, &shot, &desc, state, &bytes));
    FM_Tone_vignette = FM_Tone_rolloff = FM_Tone_split = 0;
    void *slot = malloc(bytes);
    FM_StillScratch scratch = {&slot, 1};
    FM_StillReadView input = {.pixels = actual[0], .stride = STRIDE, .rect = {0, 0, WIDTH, HEIGHT}};
    assert(slot && pass->settle(NULL, state, &input, scratch) == FM_STILL_APPLY);
    for (unsigned int y = 0; y < HEIGHT; y += 16) {
        FM_StillWriteView out = {.pixels = actual[y], .stride = STRIDE, .rect = {0, y, WIDTH, 16}};
        pass->stages[0].run.rows(NULL, state, &out, scratch);
    }
    assert(!memcmp(expected, actual, sizeof actual));
    free(slot);
    free(state);
}

int main(void)
{
    check_flash();
    for (int v = 0; v < X70_TONE_VIGNETTE_GRADES; ++v)
        for (int r = 0; r < X70_TONE_ROLLOFF_GRADES; ++r)
            for (int split = 0; split <= FM_TONE_PRESETS; ++split)
                check_bands(v, r, split);
    return 0;
}
