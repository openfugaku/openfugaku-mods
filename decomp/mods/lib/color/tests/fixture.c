#include "fm_color.h"

static const unsigned int white_word = FM_COLOR_RGB_TO_YUYV601_WORD(255, 255, 255);

void fm_color_test_rgb_to_ycbcr(unsigned int red, unsigned int green, unsigned int blue,
                                unsigned char *result)
{
    struct fm_color_ycbcr8 color = fm_color_rgb_to_ycbcr601(red, green, blue);
    result[0] = color.y;
    result[1] = color.cb;
    result[2] = color.cr;
}

void fm_color_test_rgb_to_ycbcr16(unsigned int red, unsigned int green, unsigned int blue,
                                  unsigned int *result)
{
    struct fm_color_ycbcr16 color = fm_color_rgb16_to_ycbcr601(red, green, blue);
    result[0] = color.y;
    result[1] = color.cb;
    result[2] = color.cr;
}

void fm_color_test_ycbcr_to_rgb(unsigned int y, unsigned int cb, unsigned int cr,
                                unsigned char *result)
{
    struct fm_color_rgb8 color = fm_color_ycbcr_to_rgb601(y, cb, cr);
    result[0] = color.red;
    result[1] = color.green;
    result[2] = color.blue;
}

void fm_color_test_chroma_delta(int cb, int cr, int *result)
{
    struct fm_color_rgb_delta delta = fm_color_ycbcr601_chroma_to_rgb_delta(cb, cr);
    result[0] = delta.red;
    result[1] = delta.green;
    result[2] = delta.blue;
}

void fm_color_test_chroma_delta_q12(int cb, int cr, int *result)
{
    struct fm_color_rgb_delta_q12 delta = fm_color_ycbcr601_chroma_to_rgb_delta_q12(cb, cr);
    result[0] = delta.red;
    result[1] = delta.green;
    result[2] = delta.blue;
}

unsigned int fm_color_test_fixed_word(void)
{
    return white_word;
}
