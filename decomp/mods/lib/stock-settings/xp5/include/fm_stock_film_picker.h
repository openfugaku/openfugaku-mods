#ifndef FM_STOCK_FILM_PICKER_H
#define FM_STOCK_FILM_PICKER_H

#include <stdbool.h>
#include <stdint.h>

#include "../../include/target/fm_xp5_film_picker.h"

struct FM_StockFilmPicker {
    void *shadow;
    int settings[3];
    int family_cursor[2];
    uint32_t hidden;
    uint32_t protected;
};

/* Called on the UI task at a qualified stock menu level change. */
bool FM_StockSettingsXp5FilmPicker(int index, int setting, struct FM_StockFilmPicker *);

#endif
