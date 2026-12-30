#ifndef FILM_TABLES_PACKED_H
#define FILM_TABLES_PACKED_H
/* A packed 17^3 table (generate.py pack): lz4 of each node's Cb, Y and Cr field as its change from the node one B
 * step (289 nodes) before, as 16-bit planes in Cb, Y, Cr order split into their low bytes then their high bytes. */
#define FILM_TABLES_NODES (17u * 17u * 17u)
#define FILM_TABLES_PACKED_SCRATCH (6u * FILM_TABLES_NODES)
/* out: the table's FILM_TABLES_NODES words. scratch: FILM_TABLES_PACKED_SCRATCH bytes. 0, or -22 for a packed
 * table that does not unpack to a whole table. */
int film_tables_unpack(const unsigned char *packed, unsigned int size, unsigned char *scratch, unsigned int *out);
#endif
