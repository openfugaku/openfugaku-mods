/* The registry index of each film setting occurrence's stock list (the body's
 * `film_lists`, in the order of stock-settings/xp5's `film_settings`), and the
 * Q menu's flat list, which lists the main setting's choices. */
#include <stddef.h>
#include "../../include/target/fm_xp5_film_picker.h"
#include "stock_settings_xp5_film_picker_target.generated.h"

#define LISTS STOCK_SETTINGS_XP5_FILM_PICKER_FILM_LISTS

static _Alignas(16) unsigned char shadow[FM_STOCK_FILM_SHADOW_BYTES];

int FM_StockSettingsXp5FilmPicker_occurrence(int index)
{
    for (unsigned int i = 0; i < STOCK_SETTINGS_XP5_FILM_PICKER_FILM_LISTS_COUNT; ++i)
        if ((int)LISTS[i] == index)
            return (int)i;
    return index == (int)STOCK_SETTINGS_XP5_FILM_PICKER_FILM_LIST_Q ? 0 : -1;
}

void *FM_StockSettingsXp5FilmPicker_shadow(void)
{
    return shadow;
}
