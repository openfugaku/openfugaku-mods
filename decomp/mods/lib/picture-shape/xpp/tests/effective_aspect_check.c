/* The carrier part: every crop, 16:9 and 1:1 included, is carried by stock's 3:2, and a stock
 * aspect change takes precedence. The INPUT bytes and stock's availability query are fixtures. */
#include "../crop-on-3-2/aspect.c"
#include <assert.h>

const unsigned int FM_PictureShape_aspectSetting = 0x202;
volatile unsigned char input_aspect[1], input_settings[1];
static int allowed_mode, queried_mode;
int ui_setting_value_passes_primary_flags(int mode, unsigned int setting, unsigned int value)
{
    assert(setting == FM_PictureShape_aspectSetting && value == FM_CAMERA_ASPECT_16_9);
    queried_mode = mode;
    return mode == allowed_mode;
}

static void check(unsigned char native, unsigned char mode, struct FM_PictureAspect selected,
                  struct FM_PictureAspect expected)
{
    input_aspect[0] = native;
    input_settings[0] = mode;
    queried_mode = -1;
    struct FM_PictureAspect actual = FM_PictureShape_effectiveAspect(selected);
    assert(actual.width == expected.width && actual.height == expected.height);
    assert(input_aspect[0] == native && input_settings[0] == mode);
}

int main(void)
{
    static const struct FM_PictureAspect crops[] = {{5, 4}, {65, 24}, {16, 9}, {1, 1}, {3, 2}};
    const struct FM_PictureAspect stock = {3, 2}, wide = {16, 9}, square = {1, 1};
    allowed_mode = 1;
    for (unsigned int i = 0; i < sizeof crops / sizeof crops[0]; ++i) {
        /* Native zero has the same initialized 3:2 interpretation as stock. */
        check(0, 1, crops[i], crops[i]);
        check(1, 1, crops[i], crops[i]);
        check(2, 1, crops[i], wide);
        check(3, 1, crops[i], square);
        /* A stock-denied mode and the mode-0x2c path reject every crop. */
        check(1, 2, crops[i], stock);
        assert(i == 4 || queried_mode == 2);
        check(1, 0x2c, crops[i], stock);
    }
    check(1, 1, (struct FM_PictureAspect){0, 1}, stock);
    check(1, 1, (struct FM_PictureAspect){1, 0}, stock);
    check(2, 1, (struct FM_PictureAspect){0, 0}, wide);
    check(3, 1, (struct FM_PictureAspect){0, 0}, square);
    check(255, 1, (struct FM_PictureAspect){5, 4}, stock);
    return 0;
}
