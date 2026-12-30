#ifndef FM_PACKED_ARTWORK_H
#define FM_PACKED_ARTWORK_H

#include <stdint.h>

/* Packed GVFF artwork, written by pack.py: large line drawings in
 * about a third of the bytes. The file opens as a GVFF without paths, so any
 * other reader of the resource draws nothing. This library expands the paths
 * a few at a time, each batch a complete GVFF, and draws the batches in
 * order; OpenVG keeps its own copy of a path, so a batch lives only until it
 * is loaded.
 *
 * After the header and paints: struct FM_PackedArtwork, then the paths. Each
 * is its segment count (unsigned LEB128, the lowest bit set for the even-odd
 * fill rule), its segments (two bits each, lowest first: close, move, line,
 * cubic) and its coordinates, each the zigzag LEB128 difference from the
 * coordinate two before it, across paths. */
#define FM_PACKED_ARTWORK_MAGIC 0x4b434150u /* "PACK", in the header's +04 */

struct FM_PackedArtwork {
    /* One coordinate unit of the packed paths, in GVFF units. */
    float step_x, step_y;
    /* The path record every path shares, but for its fill rule and counts. */
    uint32_t record[13];
    uint32_t path_count;
    /* Bytes of the smallest buffer that holds every path, one at a time. */
    uint32_t batch_bytes;
};

struct FM_PackedArtworkReader {
    const void *resource;
    const struct FM_PackedArtwork *packed;
    const unsigned char *cursor;
    unsigned int remaining;
    int x, y;
};

/* The packed part of a GVFF resource, or 0 when it is an ordinary one. */
const struct FM_PackedArtwork *FM_PackedArtwork_find(const void *resource);
/* Start reading; 0 when the resource is not packed. */
int FM_PackedArtwork_open(struct FM_PackedArtworkReader *reader, const void *resource);
/* Write the next paths that fit as one GVFF. The buffer is aligned to four
 * bytes and holds at least batch_bytes. Returns the number of paths, 0 after
 * the last one. */
unsigned int FM_PackedArtwork_next(struct FM_PackedArtworkReader *reader,
                                   void *buffer, unsigned int capacity);

#endif
