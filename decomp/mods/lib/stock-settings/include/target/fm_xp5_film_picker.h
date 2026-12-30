#ifndef FM_XP5_FILM_PICKER_H
#define FM_XP5_FILM_PICKER_H

#define FM_STOCK_FILM_SHADOW_BYTES 3072

/* The film picker part of stock-settings/xp5 that a body's wiring selects.
 * occurrence: the film setting occurrence (0 the main list, then the body's
 * other stored film lists) whose stock list has the registry index `index`, or
 * -1 when the body's picker filters no such list. shadow: the storage of the
 * compact copy, FM_STOCK_FILM_SHADOW_BYTES long and 16-byte aligned, or NULL. */
int FM_StockSettingsXp5FilmPicker_occurrence(int index);
void *FM_StockSettingsXp5FilmPicker_shadow(void);

#endif
