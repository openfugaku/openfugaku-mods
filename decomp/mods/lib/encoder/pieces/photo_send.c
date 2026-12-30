#include "fm_photo_send.h"

/* Stock reads a picture's header by asking for everything and using at most this much. */
#define HEADER_BYTES 0x100000u

int FM_PhotoSendServe(const struct FM_PhotoSendPiece *piece, unsigned int offset, unsigned int limit,
                      struct FM_PhotoSendSpan *span)
{
    unsigned int wanted, loaded;

    if (offset < piece->start || offset >= piece->end)
        return 0;
    wanted = piece->size - offset;
    if (!limit) {
        if (wanted > HEADER_BYTES)
            wanted = HEADER_BYTES;
    } else if (limit < wanted) {
        wanted = limit;
    }
    loaded = piece->end - offset;
    if (loaded < wanted && wanted <= piece->capacity - FM_PHOTO_SEND_ALIGNMENT)
        return 0;
    span->offset = offset - piece->start;
    span->length = limit && wanted < loaded ? wanted : loaded;
    return 1;
}

int FM_PhotoSendPlan(struct FM_PhotoSendPiece *piece, unsigned int offset)
{
    if (offset >= piece->size)
        return 0;
    piece->start = offset & ~(FM_PHOTO_SEND_ALIGNMENT - 1u);
    piece->end = piece->size - piece->start > piece->capacity ? piece->start + piece->capacity : piece->size;
    return 1;
}
