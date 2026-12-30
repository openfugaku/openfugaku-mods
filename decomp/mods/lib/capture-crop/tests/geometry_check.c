#include "fm_capture_crop.h"

#include <stdio.h>

struct expected {
    unsigned int zoom_numerator, zoom_denominator, aspect_width, aspect_height;
    unsigned int frame_width, frame_height, left, top, right, bottom;
};

static const struct expected cases[] = {
    {1, 1, 17, 6, 4896, 3264, 0, 768, 4896, 2496},
    {1, 1, 65, 24, 4896, 3264, 0, 728, 4896, 2536},
    {1, 1, 47, 20, 4896, 3264, 0, 590, 4896, 2674},
    {1, 1, 16, 9, 4896, 3264, 0, 254, 4896, 3008},
    {1, 1, 4, 3, 4896, 3264, 272, 0, 4624, 3264},
    {1, 1, 5, 4, 4896, 3264, 408, 0, 4488, 3264},
    {1, 1, 7, 6, 4896, 3264, 544, 0, 4352, 3264},
    {1, 1, 1, 1, 4896, 3264, 816, 0, 4080, 3264},
    {3920, 4896, 3, 2, 4896, 3264, 488, 326, 4408, 2938},
    {2744, 4896, 3, 2, 4896, 3264, 1076, 718, 3820, 2546},
    {3920, 4896, 16, 9, 4896, 3264, 488, 528, 4408, 2734},
    {2744, 4896, 16, 9, 4896, 3264, 1076, 860, 3820, 2404},
    {3920, 4896, 1, 1, 4896, 3264, 1142, 326, 3754, 2938},
    {2744, 4896, 1, 1, 4896, 3264, 1534, 718, 3362, 2546},
    {3920, 4896, 65, 24, 4896, 3264, 488, 908, 4408, 2356},
    {3, 4, 1, 1, 4000, 3000, 874, 374, 3124, 2624},
};

int main(void)
{
    unsigned int index, failures = 0;
    for (index = 0; index < sizeof cases / sizeof cases[0]; ++index) {
        const struct expected *want = &cases[index];
        struct FM_capture_crop capture = {want->zoom_numerator, want->zoom_denominator,
                                          want->aspect_width, want->aspect_height};
        struct FM_crop_rectangle got = {0};
        if (!FM_capture_crop_bounds(&capture, want->frame_width, want->frame_height, &got) ||
            got.left != want->left || got.top != want->top || got.right != want->right ||
            got.bottom != want->bottom || got.width != want->frame_width ||
            got.height != want->frame_height) {
            printf("case %u: got %u,%u,%u,%u of %ux%u; wanted %u,%u,%u,%u of %ux%u\n",
                   index, got.left, got.top, got.right, got.bottom, got.width, got.height,
                   want->left, want->top, want->right, want->bottom,
                   want->frame_width, want->frame_height);
            ++failures;
        }
    }
    {
        struct FM_capture_crop native = {1, 1, 3, 2};
        struct FM_capture_crop custom = {1, 1, 16, 9};
        struct FM_capture_crop invalid = {0, 1, 3, 2};
        struct FM_crop_rectangle got = {0};
        struct FM_capture_crop overzoom = {2, 1, 3, 2};
        struct FM_capture_crop no_aspect = {1, 1, 0, 2};
        struct FM_capture_crop large_zoom = {65536, 65536, 3, 2};
        struct FM_capture_crop large_denominator = {1, 65536, 3, 2};
        struct FM_capture_crop large_aspect = {1, 1, 65536, 2};
        struct FM_capture_crop tiny_zoom = {1, 65535, 3, 2};
        if (FM_capture_crop_bounds(&native, 4896, 3264, &got) ||
            !FM_capture_crop_bounds(&custom, 4000, 3000, &got) ||
            got.left != 0 || got.top != 374 || got.right != 4000 || got.bottom != 2624 ||
            FM_capture_crop_bounds(&invalid, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&overzoom, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&no_aspect, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&large_zoom, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&large_denominator, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&large_aspect, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&tiny_zoom, 100, 100, &got) ||
            FM_capture_crop_bounds(0, 4896, 3264, &got) ||
            FM_capture_crop_bounds(&native, 0, 3264, &got) ||
            FM_capture_crop_bounds(&native, 4896, 0, &got) ||
            FM_capture_crop_bounds(&native, 16385, 3264, &got)) {
            puts("native-aspect skip, custom-frame crop, or invalid-input check failed");
            ++failures;
        }
    }
    return failures ? 1 : 0;
}
