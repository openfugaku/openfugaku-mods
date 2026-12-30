#ifndef FM_PHOTO_SEND_H
#define FM_PHOTO_SEND_H

/* A photo being sent, and the piece of it that is in the send buffer.
 * Offsets are bytes from the start of the file. */
struct FM_PhotoSendPiece {
    unsigned int size;       /* the file */
    unsigned int capacity;   /* the send buffer */
    unsigned int start, end; /* in the buffer; equal when nothing is */
};

struct FM_PhotoSendSpan {
    unsigned int offset, length; /* offset from the start of the buffer */
};

/* A piece starts at a multiple of this, so the SD card is read from a sector boundary. */
#define FM_PHOTO_SEND_ALIGNMENT 0x8000u

/* Answer a request for ``limit`` bytes at ``offset`` (0: as many as there are) from the
 * loaded piece. Returns 0 when another piece has to be loaded first. A request that fits in
 * the buffer is always answered whole; a larger one ends where the piece does. */
int FM_PhotoSendServe(const struct FM_PhotoSendPiece *piece, unsigned int offset, unsigned int limit,
                      struct FM_PhotoSendSpan *span);

/* Choose the piece to load for a request at ``offset``. Returns 0 past the end of the file. */
int FM_PhotoSendPlan(struct FM_PhotoSendPiece *piece, unsigned int offset);

#endif
