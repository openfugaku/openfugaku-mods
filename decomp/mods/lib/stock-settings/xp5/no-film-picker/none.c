/* No compact film picker on this body: stock's pickers stay as they are. */
#include <stddef.h>
#include "../../include/target/fm_xp5_film_picker.h"

int FM_StockSettingsXp5FilmPicker_occurrence(int index)
{
    (void)index;
    return -1;
}

void *FM_StockSettingsXp5FilmPicker_shadow(void)
{
    return NULL;
}
