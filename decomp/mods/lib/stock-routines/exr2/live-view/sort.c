/* s54u_measure_scene_contrast sorts 256 halfwords 14 times per second of live
 * view, and stock's exchange sort makes 32,640 comparisons each time. A Shell
 * sort with Ciura's gaps leaves the same ascending order. */
#include "../../include/fm_stock_routines.h"
#include "x70mod.h"

void s53c_sort_profile_halfwords(short *values, unsigned int count)
{
    static const unsigned char gaps[] = {132, 57, 23, 10, 4, 1};
    unsigned int g, i, j;
    for (g = 0; g < sizeof gaps; ++g) {
        unsigned int gap = gaps[g];
        for (i = gap; i < count; ++i) {
            short value = values[i];
            for (j = i; j >= gap && values[j - gap] > value; j -= gap) values[j] = values[j - gap];
            values[j] = value;
        }
    }
}
FM_OVERRIDE(s53c_sort_profile_halfwords);

bool FM_StockRoutines_liveViewReplaced(void)
{
    return true;
}
