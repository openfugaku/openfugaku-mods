#include "include/fm_stock_aspect_saved.h"

enum {
    ASPECT_3_2 = 1,
    ASPECT_65_24 = 4,
    ASPECT_7_6 = 6,
};

void FM_StockAspectSaved_filter(uint8_t *record, const unsigned int *offsets,
                                unsigned int count)
{
    for (unsigned int i = 0; i < count; ++i) {
        uint8_t *aspect = record + offsets[i];

        if (*aspect == ASPECT_65_24 || *aspect == ASPECT_7_6)
            *aspect = ASPECT_3_2;
    }
}
