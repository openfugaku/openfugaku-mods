/* Host check for the X-T3 live view desqueeze geometry (fit.c): every factor over the rear
 * screen's 720x480 picture and a viewfinder-sized one, and the layers it must leave alone. */
#include "live_fit.h"
#include "fm_desqueeze_choices.h"
#include <assert.h>
#include <stdio.h>

enum { UNITY = LIVE_UNITY_STEP };
static const unsigned int ratios[] = { FM_DESQUEEZE_CHOICES(FM_DESQUEEZE_RATIO) };

static struct live_layer unity(unsigned int x, unsigned int y, unsigned int w, unsigned int h)
{
    struct live_layer layer = {x, y, w, h, w, h, UNITY, UNITY};
    return layer;
}

static void check_fit(struct live_layer stock, unsigned int ratio)
{
    struct live_layer layer = stock;
    unsigned int expected = (stock.height * 100 + ratio / 2) / ratio, row;
    assert(live_fit(&layer, ratio));
    /* Width, source and horizontal sampling stay; the height shrinks by the factor. */
    assert(layer.x == stock.x && layer.width == stock.width && layer.step_x == UNITY);
    assert(layer.source_width == stock.source_width && layer.source_height == stock.source_height);
    assert(layer.height == expected);
    /* Centered in the stock rectangle, to within a row. */
    assert(layer.y == stock.y + (stock.height - expected) / 2);
    assert(layer.y + layer.height <= stock.y + stock.height);
    /* The whole source is shown: the last output row samples the source's last rows, never
     * past it (the LCDC limit the emulator's decoder checks), and the steps fit 15 bits. */
    assert(layer.step_y > UNITY && layer.step_y < 0x8000);
    row = (layer.height - 1) * layer.step_y >> 12;
    assert(row < stock.source_height && row + ratio / 50 + 1 >= stock.source_height - 1);
    /* The corrected shape: output height times the factor gives the source height. */
    assert(layer.height * ratio + ratio >= stock.source_height * 100 &&
           layer.height * ratio <= stock.source_height * 100 + ratio);
}

int main(void)
{
    struct live_layer layer;
    unsigned int i;
    /* The saved screen setting indexes these rows in this order. */
    static const unsigned int expected[] = {0, 125, 133, 150, 160, 180, 200};
    assert(sizeof ratios == sizeof expected);
    for (i = 0; i < sizeof ratios / sizeof ratios[0]; i++)
        assert(ratios[i] == expected[i]);
    layer = unity(0, 0, 720, 480);
    assert(!live_fit(&layer, ratios[0]));
    for (i = 1; i < sizeof ratios / sizeof ratios[0]; i++) {
        check_fit(unity(0, 0, 720, 480), ratios[i]);
        check_fit(unity(0, 43, 1024, 682), ratios[i]);
        check_fit(unity(16, 8, 640, 426), ratios[i]);
    }
    /* 1.33X over 720x480: 361 rows from y 59. */
    layer = unity(0, 0, 720, 480);
    assert(live_fit(&layer, 133) && layer.height == 361 && layer.y == 59 && layer.step_y == 5446);
    /* OFF, 1.00X and out-of-range factors leave the layer as it was. */
    for (i = 0; i < 4; i++) {
        static const unsigned int off[] = {0, 100, 201, 1000};
        layer = unity(0, 0, 720, 480);
        assert(!live_fit(&layer, off[i]));
        assert(layer.y == 0 && layer.height == 480 && layer.step_y == UNITY);
    }
    /* Layers stock already scales or crops stay stock's. */
    layer = unity(0, 0, 720, 480); layer.step_y = 0x1800;
    assert(!live_fit(&layer, 150) && layer.step_y == 0x1800 && layer.height == 480);
    layer = unity(0, 0, 720, 480); layer.step_x = 0x0800;
    assert(!live_fit(&layer, 150) && layer.height == 480);
    layer = unity(0, 0, 720, 480); layer.source_height = 960;
    assert(!live_fit(&layer, 150) && layer.height == 480);
    layer = unity(0, 0, 720, 480); layer.source_width = 1440;
    assert(!live_fit(&layer, 150) && layer.height == 480);
    layer = unity(0, 0, 720, 1);
    assert(!live_fit(&layer, 150) && layer.height == 1);
    puts("desqueeze fit: ok");
    return 0;
}
