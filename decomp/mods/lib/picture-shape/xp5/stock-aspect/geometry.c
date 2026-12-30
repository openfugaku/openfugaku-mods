#include "fm_xp5_aspect_geometry.h"

/* Positive when `ratio` is wider than width:height, negative when taller. */
static int compare(const unsigned short ratio[2], uint32_t width, uint32_t height)
{
    uint64_t left = (uint64_t)ratio[0] * height, right = (uint64_t)ratio[1] * width;
    return left > right ? 1 : left < right ? -1 : 0;
}

int FM_Xp5Aspect_native(const unsigned short ratio[2])
{
    static const struct { unsigned char width, height, code; } offered[] = {
        {4, 3, FM_STOCK_ASPECT_4_3}, {3, 2, FM_STOCK_ASPECT_3_2}, {16, 9, FM_STOCK_ASPECT_16_9},
        {1, 1, FM_STOCK_ASPECT_1_1}, {5, 4, FM_STOCK_ASPECT_5_4},
    };
    if (!ratio[0] || !ratio[1])
        return -1;
    for (unsigned int i = 0; i < sizeof offered / sizeof offered[0]; ++i)
        if (!compare(ratio, offered[i].width, offered[i].height))
            return offered[i].code;
    return -1;
}

unsigned int FM_Xp5Aspect_code(const unsigned short ratio[2])
{
    int native = FM_Xp5Aspect_native(ratio);
    if (native >= 0)
        return (unsigned int)native;
    return ratio[1] && !compare(ratio, 7, 6) ? FM_STOCK_ASPECT_7_6 : FM_STOCK_ASPECT_65_24;
}

unsigned int FM_Xp5Aspect_enclosing(const unsigned short ratio[2])
{
    if (compare(ratio, 16, 9) >= 0)
        return FM_STOCK_ASPECT_16_9;
    if (compare(ratio, 3, 2) > 0)
        return FM_STOCK_ASPECT_3_2;
    if (compare(ratio, 1, 1) <= 0)
        return FM_STOCK_ASPECT_1_1;
    if (compare(ratio, 5, 4) <= 0)
        return FM_STOCK_ASPECT_5_4;
    if (compare(ratio, 4, 3) <= 0)
        return FM_STOCK_ASPECT_4_3;
    return FM_STOCK_ASPECT_3_2;
}

void FM_Xp5Aspect_crop(const unsigned short ratio[2], const uint32_t base[2], uint32_t out[2])
{
    out[0] = base[0];
    out[1] = base[1];
    if (!ratio[0] || !ratio[1])
        return;
    if (compare(ratio, base[0], base[1]) > 0) {
        /* Nearest multiple of 8: stock's 16:9 height of 7728 is 4344. */
        uint32_t height = (uint32_t)(((uint64_t)base[0] * ratio[1] + 4u * ratio[0]) /
                                     (8u * ratio[0])) * 8u;
        out[1] = height < base[1] ? height : base[1];
        if (out[1] < 8)
            out[1] = 8;
    } else {
        /* The multiple of 16 below: stock's 4:3 width of 5152 is 6864. */
        uint32_t width = (uint32_t)((uint64_t)base[1] * ratio[0] / ratio[1]) & ~15u;
        out[0] = width < base[0] ? width : base[0];
        if (out[0] < 16)
            out[0] = 16;
    }
}

/* Words of a live-view record. */
enum { TOP = 6, BOTTOM, LEFT, RIGHT, WIDTH, HEIGHT, X, Y };

void FM_Xp5Aspect_view(const unsigned short ratio[2], const uint32_t frame[FM_STOCK_VIEW_WORDS],
                         uint32_t out[FM_STOCK_VIEW_WORDS])
{
    for (unsigned int i = 0; i < FM_STOCK_VIEW_WORDS; ++i)
        out[i] = frame[i];
    if (!ratio[0] || !ratio[1])
        return;
    if (compare(ratio, frame[WIDTH], frame[HEIGHT]) > 0) {
        uint32_t height = (uint32_t)((uint64_t)frame[WIDTH] * ratio[1] / ratio[0]);
        height = height ? height : 1;
        uint32_t cut = frame[HEIGHT] - height, above = cut / 2;
        out[HEIGHT] = height;
        out[TOP] += above;
        out[BOTTOM] += cut - above;
        out[Y] += above;
    } else {
        uint32_t width = (uint32_t)((uint64_t)frame[HEIGHT] * ratio[0] / ratio[1]);
        width = !width ? 1 : width < frame[WIDTH] ? width : frame[WIDTH];
        uint32_t cut = frame[WIDTH] - width, before = cut / 2;
        out[WIDTH] = width;
        out[LEFT] += before;
        out[RIGHT] += cut - before;
        out[X] += before;
    }
}

/* The ratio each stock code stands for, as the catalog names it. */
static const unsigned short code_ratio[][2] = {
    [FM_STOCK_ASPECT_4_3] = {4, 3}, [FM_STOCK_ASPECT_3_2] = {3, 2}, [FM_STOCK_ASPECT_16_9] = {16, 9},
    [FM_STOCK_ASPECT_1_1] = {1, 1}, [FM_STOCK_ASPECT_65_24] = {65, 24}, [FM_STOCK_ASPECT_5_4] = {5, 4},
    [FM_STOCK_ASPECT_7_6] = {7, 6},
};

const unsigned short *FM_Xp5Aspect_ratioForCode(unsigned int code)
{
    return code < sizeof code_ratio / sizeof code_ratio[0] ? code_ratio[code] : 0;
}
