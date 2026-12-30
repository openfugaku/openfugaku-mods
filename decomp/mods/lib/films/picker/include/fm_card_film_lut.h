#ifndef FM_CARD_FILM_LUT_H
#define FM_CARD_FILM_LUT_H

#define FM_CARD_FILM_LUT_NODES (17u * 17u * 17u)
#define FM_CARD_FILM_LUT_BYTES (16u + FM_CARD_FILM_LUT_NODES * 4u)

/* The prepared LUT engine alternates two identities outside the card range.
 * The inactive identity is only occupied during a validated handoff. */
#define FM_PREPARED_LUT_FIRST 216u
#define FM_PREPARED_LUT_COUNT 2u
static inline int FM_FilmIsPreparedLut(unsigned int id)
{
    return id - FM_PREPARED_LUT_FIRST < FM_PREPARED_LUT_COUNT;
}

static inline int FM_FilmLutNodesValid(const unsigned int *nodes)
{
    for (unsigned int i = 0; i < FM_CARD_FILM_LUT_NODES; ++i) {
        unsigned int node = nodes[i];
        if ((node & 2047u) > 2040u || ((node >> 11) & 1023u) > 1020u || (node >> 21) > 2040u)
            return 0;
    }
    return 1;
}

/* The destination is the still's private spare-memory lease. */
int FM_CardFilmLut_available(unsigned int id);
int FM_CardFilmLut_copy(unsigned int id, unsigned int nodes[FM_CARD_FILM_LUT_NODES]);
/* The table's checksum, which tells one from another; 0: none. */
unsigned int FM_CardFilmLut_crc(unsigned int id);

#endif
