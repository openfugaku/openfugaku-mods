#ifndef FM_FILM_NAMES_H
#define FM_FILM_NAMES_H

/* Canonical order starts with the stock films, followed by the built-ins
 * through ACROS Green, then Warm Chrome. Aliases are input only. */
enum { FM_FilmNames_StockCount = 11, FM_FilmNames_ThroughAcros = 21 };
/* Both spellings ignore ASCII case. Only film names treat a hyphen as
 * a space. Punctuation in SD card filenames is significant. */
enum FM_FilmSpelling { FM_FilmSpelling_Name, FM_FilmSpelling_Filename };
int FM_FilmNames_match(const char *left, const char *right, enum FM_FilmSpelling spelling);

int FM_FilmNames_id(unsigned int index);
int FM_FilmNames_lookup(const char *name);
const char *FM_FilmNames_name(int id);

#endif
