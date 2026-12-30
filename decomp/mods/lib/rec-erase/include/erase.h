#ifndef FM_REC_ERASE_H
#define FM_REC_ERASE_H

struct FM_RecPhoto;

/* The verification reads the file into the caller's scratch, this many
 * bytes at a time. */
#define FM_REC_ERASE_SCRATCH_BYTES 16384u

/* Blocking, delivery worker only. Supply the queued photo and the authenticated
 * recipient's SHA-256 of the entire downloaded JPEG, and an idle uncached
 * scratch of at least FM_REC_ERASE_SCRATCH_BYTES that no DMA request owns.
 * The scratch is free again when this returns, even after an abandoned scan.
 * Only 1 confirms removal and catalog refresh. A 0 after an I/O error does
 * not guarantee file presence. */
int FM_RecErase_original(const struct FM_RecPhoto *photo, unsigned bytes,
                         const unsigned char digest[32], void *scratch, unsigned scratch_bytes);

#endif
