#ifndef FM_FILM_RAW_CONVERSION_H
#define FM_FILM_RAW_CONVERSION_H

/* The film of RAW CONVERSION, for a page that draws its own list (lib/raw-develop). */
void FM_filmRawApply(unsigned int setting, unsigned int key);
unsigned int FM_filmRawChoices(unsigned short *keys, unsigned int capacity);
const char *FM_filmRawName(unsigned int key);
unsigned int FM_filmRawLut(void);
void FM_filmRawRestoreLut(unsigned int fingerprint);
/* What a conversion develops besides its film: NULL clears. */
struct FM_FilmGrade;
void FM_filmRawSetGrade(const struct FM_FilmGrade *grade);
int xpp_menu_stock_transient_shown(unsigned int setting, unsigned int *key);

#endif
