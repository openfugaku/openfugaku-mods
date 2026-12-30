/* A value's name on Fn and in the Quick Menu: never a text resource's raw
 * bytes ("RXTX"), and the focal length stock draws, never a placeholder. */
#include "x70_stock_captions.h"

enum { LAST = 0xde6, LIMIT = 0x2000000 };

int main(void)
{
    const unsigned int address = 0x390000;
    if (!x70_stock_caption_is_string(address, LAST, LIMIT, 0)) return 1;
    if (x70_stock_caption_is_string(address, LAST, LIMIT, 1)) return 2;
    if (x70_stock_caption_is_string(LAST, LAST, LIMIT, 0)) return 3;
    if (x70_stock_caption_is_string(0xff0005a8u, LAST, LIMIT, 0)) return 4;
    /* Captions selection_value_renderer.c draws, by choice and lens. */
    static const unsigned int stock[2][3] = {{0xdd7, 0xdd5, 0xdd6}, {0xdd7, 0xdd3, 0xdd4}};
    for (int wide = 0; wide < 2; ++wide)
        for (unsigned int key = 0; key < 3; ++key)
            if (x70_teleconverter_caption(key, wide) != stock[wide][key]) return 5;
    return 0;
}
