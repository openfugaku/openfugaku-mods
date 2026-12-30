#include <assert.h>
#include <string.h>

#include "fm_crop_focal_length.h"

static void expect(uint32_t lens, unsigned int zoom, const char *want)
{
    char text[24];
    size_t length = FM_CropFocalLength_label(text, sizeof text, lens, zoom);
    assert(strcmp(text, want) == 0);
    assert(length == strlen(want));
}

int main(void)
{
    char small[8];
    /* XF23mmF1.4 R reports a 35.0 mm equivalent (captured lens data, 350 in 0.1 mm). */
    expect(3500, 100, "35mm");
    expect(3500, 125, "44mm (1.25x)");
    expect(3500, 140, "49mm (1.40x)");
    expect(3500, 160, "56mm (1.60x)");
    expect(3500, 200, "70mm (2.00x)");
    /* XF16-80mm at its long end: 120 mm equivalent. */
    expect(12000, 200, "240mm (2.00x)");
    /* No focal length from the lens or the adapter setting: the factor only. */
    expect(0, 100, "1.00x");
    expect(0, 140, "1.40x");
    assert(FM_CropFocalLength_equivalent(3500, 140) == 49);
    assert(FM_CropFocalLength_equivalent(2250, 125) == 28); /* 28.125 */
    assert(FM_CropFocalLength_equivalent(0, 200) == 0);
    /* Too small: nothing written but the terminator. */
    assert(FM_CropFocalLength_label(small, sizeof small, 3500, 140) == 0 && small[0] == 0);
    assert(FM_CropFocalLength_label(small, sizeof small, 0, 140) == 5);
    /* "49mm (1.40x)" is 12 bytes: 13 fit it with the terminator, 12 do not. */
    char exact[13];
    assert(FM_CropFocalLength_label(exact, 13, 3500, 140) == 12 && strcmp(exact, "49mm (1.40x)") == 0);
    assert(FM_CropFocalLength_label(exact, 12, 3500, 140) == 0 && exact[0] == 0);
    return 0;
}
