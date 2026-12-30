#include "fm_exif_dimensions.h"
#include <assert.h>

/* The FocusPixel moves with a crop's corner; one the crop cut off is absent. */
static void check_focus_pixel(void)
{
    unsigned char file[128] = {
        [5] = 124, [12] = 'I', 'I', 42, 0, 8,
        [20] = 1, 0, 0x69, 0x87, 4, 0, 1, 0, 0, 0, 26,
        [38] = 1, 0, 0x7c, 0x92, 7, 0, 30, 0, 0, 0, 44, 0, 0, 0,
        [56] = 'F', 'U', 'J', 'I', 'F', 'I', 'L', 'M', 12, 0, 0, 0,
        1, 0, 0x23, 0x10, 3, 0, 2, 0, 0, 0, 100, 0, 80, 0
    };
    assert(!FM_PictureMetadata_editFocusPixel(file, 127, -10, -20, 90, 60));
    assert(FM_PictureMetadata_editFocusPixel(file, 128, -10, -20, 90, 60) == 1);
    assert(file[78] == 90 && file[80] == 60);
    assert(FM_PictureMetadata_editFocusPixel(file, 128, 1, 0, 90, 60) == 1);
    assert(file[78] == 0xff && file[79] == 0xff && file[80] == 0xff && file[81] == 0xff);
}

int main(void)
{
    check_focus_pixel();
    unsigned char file[64] = {
        [5] = 60, [12] = 'I', 'I', 42, 0, 8,
        [20] = 1, 0, 0x69, 0x87, 4, 0, 1, 0, 0, 0, 26,
        [38] = 2, 0, 2, 0xa0, 3, 0, 1, 0, 0, 0, 100, 0, 0, 0,
        3, 0xa0, 4, 0, 1, 0, 0, 0, 80
    };
    assert(!FM_PictureMetadata_editDimensions(file, 63, 100, 80, 75, 60));
    assert(!FM_PictureMetadata_editDimensions(file, 64, 100, 81, 75, 60));
    assert(file[48] == 100 && file[60] == 80);
    assert(FM_PictureMetadata_editDimensions(file, 64, 100, 80, 75, 60) == 2);
    assert(file[48] == 75 && file[60] == 60);
    file[38] = 3;
    assert(!FM_PictureMetadata_editDimensions(file, 64, 75, 60, 100, 80));
    return 0;
}
