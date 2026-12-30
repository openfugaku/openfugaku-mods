#include <assert.h>
#include <string.h>
#include "fm_decimal.h"

static void check_size(unsigned int width, unsigned int height, const char *expected)
{
    char text[FM_IMAGE_SIZE_TEXT_BYTES];
    FM_formatImageSize(text, width, height);
    assert(!strcmp(text, expected));
}

int main(void)
{
    char text[24], *end;
    end = FM_putDecimal(text, 0);
    assert(!strcmp(text, "0") && end == text + 1);
    end = FM_putDecimal(text, 4294967295u);
    assert(!strcmp(text, "4294967295") && end == text + 10);
    end = FM_putDecimal(text, 1207);
    assert(!strcmp(text, "1207") && end == text + 4);
    check_size(4896, 3264, "4896×3264 (16M)");
    check_size(3456, 2304, "3456×2304 (8.0M)");
    check_size(2496, 1664, "2496×1664 (4.2M)");
    check_size(3264, 3264, "3264×3264 (11M)");
    check_size(1000, 9950, "1000×9950 (10M)");
    check_size(1000, 10499, "1000×10499 (10M)");
    check_size(1000, 10500, "1000×10500 (11M)");
    check_size(65535, 65535, "65535×65535 (4295M)");
    return 0;
}
