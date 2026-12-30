#ifndef FM_FILM_ROWS_H
#define FM_FILM_ROWS_H

#include <stdbool.h>
#include <stdint.h>

/* Stock's per-row choice test answers 0 or 1 for a shown row, 2 for a grayed
 * row and 3 for a hidden one; the list stepper skips every row of 2 or more. */
#define FM_FILM_ROW_HIDDEN 3
/* The key stock asks with to test a whole setting rather than one choice. */
#define FM_FILM_WHOLE_SETTING_KEY 0x1a

enum FM_FilmRowScope {
    FM_FILM_ROW_SCOPE_MAIN,
    FM_FILM_ROW_SCOPE_ACROS,
    FM_FILM_ROW_SCOPE_MONOCHROME,
};

/* What the platform part sampled for one film list. `hidden` holds the keys
 * the preferences hide (a family key hides its four variants); `protected`
 * holds the variant keys that stay offered: the effective film, the stored
 * films of the list and of the FS slots. An unresolved sample hides nothing. */
struct FM_FilmRows {
    uint32_t hidden;
    uint32_t protected;
    bool resolved;
};

/* The status of one row of a film list: `stock` is what stock answered for
 * `key`. A row stock already grays or hides, a key that is no film and the
 * whole-setting query pass through. A hidden variant answers 3 unless it is
 * protected; a family parent (20, 7) answers 3 only when none of its four
 * variants is offered. When no row of the list would be offered, every row
 * passes through, so a list never loses all its rows. */
unsigned int FM_FilmRowStatus(const struct FM_FilmRows *, enum FM_FilmRowScope scope,
                              unsigned int key, unsigned int stock);

#endif
