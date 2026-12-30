/* Host checks for the packed 4:2:2 plane mirror (left-right and up-down). */
#include "fm_plane_rotate.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 4 pixels wide, 2 high; pair bytes are {Y0, Y1, Cb, Cr}. */
static const unsigned char SAMPLE[16] = {
    10, 20, 100, 110, 30, 40, 120, 130,
    50, 60, 140, 150, 70, 80, 160, 170,
};
static const unsigned char SAMPLE_H[16] = {
    40, 30, 120, 130, 20, 10, 100, 110,
    80, 70, 160, 170, 60, 50, 140, 150,
};
static const unsigned char SAMPLE_V[16] = {
    50, 60, 140, 150, 70, 80, 160, 170,
    10, 20, 100, 110, 30, 40, 120, 130,
};

static unsigned char *padded(const unsigned char *bytes, unsigned width, unsigned height,
                             unsigned pitch)
{
    unsigned char *p = malloc((size_t)pitch * height);
    assert(p);
    memset(p, 0xa5, (size_t)pitch * height);
    for (unsigned y = 0; y < height; ++y) memcpy(p + (size_t)y * pitch, bytes + (size_t)y * width * 2u,
                                                 (size_t)width * 2u);
    return p;
}

static unsigned yield_calls;
static void count_yield(void *context) { (void)context; ++yield_calls; }

static void test_exact_and_involution(void)
{
    unsigned char *p = padded(SAMPLE, 4, 2, 12);
    assert(FM_PlaneRotate_mirror422(p, 4, 2, 12, FM_PLANE_MIRROR_LEFT_RIGHT, 0, 0));
    for (unsigned y = 0; y < 2; ++y) {
        assert(!memcmp(p + (size_t)y * 12, SAMPLE_H + (size_t)y * 8, 8));
        assert(p[(size_t)y * 12 + 8] == 0xa5); /* pitch padding untouched */
    }
    assert(FM_PlaneRotate_mirror422(p, 4, 2, 12, FM_PLANE_MIRROR_LEFT_RIGHT, 0, 0));
    for (unsigned y = 0; y < 2; ++y) assert(!memcmp(p + (size_t)y * 12, SAMPLE + (size_t)y * 8, 8));
    free(p);

    p = padded(SAMPLE, 4, 2, 12);
    assert(FM_PlaneRotate_mirror422(p, 4, 2, 12, FM_PLANE_MIRROR_UP_DOWN, 0, 0));
    for (unsigned y = 0; y < 2; ++y) {
        assert(!memcmp(p + (size_t)y * 12, SAMPLE_V + (size_t)y * 8, 8));
        assert(p[(size_t)y * 12 + 8] == 0xa5);
    }
    assert(FM_PlaneRotate_mirror422(p, 4, 2, 12, FM_PLANE_MIRROR_UP_DOWN, 0, 0));
    for (unsigned y = 0; y < 2; ++y) assert(!memcmp(p + (size_t)y * 12, SAMPLE + (size_t)y * 8, 8));
    free(p);
}

static void test_refusals(void)
{
    unsigned char original[64];
    unsigned char *p = padded(SAMPLE, 4, 2, 12);
    memcpy(original, p, 24);
    /* Odd width, odd height, zero dimensions, small or unaligned pitch, bad axis. */
    assert(!FM_PlaneRotate_mirror422(p, 3, 2, 12, FM_PLANE_MIRROR_LEFT_RIGHT, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p, 4, 1, 12, FM_PLANE_MIRROR_UP_DOWN, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p, 0, 2, 12, FM_PLANE_MIRROR_LEFT_RIGHT, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p, 4, 0, 12, FM_PLANE_MIRROR_UP_DOWN, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p, 4, 2, 7, FM_PLANE_MIRROR_LEFT_RIGHT, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p, 4, 2, 10, FM_PLANE_MIRROR_UP_DOWN, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p, 4, 2, 12, 2, 0, 0));
    assert(!FM_PlaneRotate_mirror422(0, 4, 2, 12, FM_PLANE_MIRROR_LEFT_RIGHT, 0, 0));
    assert(!FM_PlaneRotate_mirror422(p + 1, 4, 2, 12, FM_PLANE_MIRROR_UP_DOWN, 0, 0));
    assert(!memcmp(p, original, 24));
    free(p);
}

static void test_yield_and_large(void)
{
    const unsigned w = 480, h = 320, pitch = 2 * w;
    unsigned char *p = malloc((size_t)pitch * h);
    assert(p);
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            unsigned char *pair = p + (size_t)y * pitch + (size_t)(x & ~1u) * 2u;
            pair[x & 1u] = (unsigned char)((x + y) & 0xffu);
            pair[2] = (unsigned char)(x / 2);
            pair[3] = (unsigned char)(y / 2);
        }
    yield_calls = 0;
    assert(FM_PlaneRotate_mirror422(p, w, h, pitch, FM_PLANE_MIRROR_LEFT_RIGHT, count_yield, 0));
    assert(yield_calls > 0);
    /* After left-right mirror, pixel (x, y) comes from old (w-1-x, y). */
    for (unsigned y = 0; y < h; y += 37)
        for (unsigned x = 0; x < w; x += 53) {
            const unsigned oldx = w - 1u - x;
            const unsigned char *pair = p + (size_t)y * pitch + (size_t)(x & ~1u) * 2u;
            assert(pair[x & 1u] == (unsigned char)((oldx + y) & 0xffu));
            assert(pair[2] == (unsigned char)(oldx / 2));
        }
    yield_calls = 0;
    assert(FM_PlaneRotate_mirror422(p, w, h, pitch, FM_PLANE_MIRROR_UP_DOWN, count_yield, 0));
    assert(yield_calls > 0);
    for (unsigned y = 0; y < h; y += 37)
        for (unsigned x = 0; x < w; x += 53) {
            const unsigned oldx = w - 1u - x, oldy = h - 1u - y;
            const unsigned char *pair = p + (size_t)y * pitch + (size_t)(x & ~1u) * 2u;
            assert(pair[x & 1u] == (unsigned char)((oldx + oldy) & 0xffu));
            assert(pair[3] == (unsigned char)(oldy / 2));
        }
    free(p);
}

int main(void)
{
    test_exact_and_involution();
    test_refusals();
    test_yield_and_large();
    printf("plane-rotate mirror: all checks passed\n");
    return 0;
}
