#ifndef FM_FILM_GROUPS_H
#define FM_FILM_GROUPS_H

/* The MONOCHROME films by stable ID, in the order of the filters: STD, Ye, R, G. */
#define FM_FILM_MONOCHROME_IDS 7,9,8,10

/* A row of a film list. One group of stable IDs can have several picker keys, including the
 * parent key and the individual filter keys. Added rows need film-sims. */
struct film_row {
    const char *label;
    unsigned char ids[4], id_count;
    unsigned char keys[5], key_count;
    unsigned char added;
};

/* Row of a stable ID, or -1. */
int FM_FilmGroups_findId(const struct film_row *rows, unsigned int count, unsigned int id);
/* Row to check for hiding, or -1 for an unknown key or the current group. */
int FM_FilmGroups_filterCandidate(const struct film_row *rows, unsigned int count,
                                unsigned int key, unsigned int current);

#endif
