#include <assert.h>
#include <string.h>
#include "fm_photo_send.h"

#define CAPACITY 0xc00000u
#define FIRST 0xbb8000u /* what stock itself reads */

/* Fetch the file in requests of ``part`` bytes and check that every byte arrives once, in
 * order, from inside the buffer. Returns the number of pieces loaded after the first. */
static unsigned int fetch(unsigned int size, unsigned int part)
{
    struct FM_PhotoSendPiece piece = {size, CAPACITY, 0, size < FIRST ? size : FIRST};
    struct FM_PhotoSendSpan span;
    unsigned int offset = 0, loads = 0;

    while (offset < size) {
        unsigned int limit = part < size - offset ? part : size - offset;
        if (!FM_PhotoSendServe(&piece, offset, limit, &span)) {
            assert(FM_PhotoSendPlan(&piece, offset));
            ++loads;
            assert(piece.start % FM_PHOTO_SEND_ALIGNMENT == 0);
            assert(piece.end <= size && piece.end - piece.start <= CAPACITY);
            assert(FM_PhotoSendServe(&piece, offset, limit, &span));
        }
        assert(piece.start + span.offset == offset);
        assert(span.length && span.length <= limit);
        assert(span.offset + span.length <= CAPACITY);
        if (limit <= CAPACITY - FM_PHOTO_SEND_ALIGNMENT)
            assert(span.length == limit); /* the phone gets what it asked for */
        offset += span.length;
    }
    assert(offset == size);
    return loads;
}

int main(void)
{
    static const unsigned int sizes[] = {1, FIRST - 1, FIRST, FIRST + 1, FIRST + 1000, CAPACITY, CAPACITY + 1,
                                         2 * CAPACITY, 33700000, 33786368};
    static const unsigned int parts[] = {0x8001, 0x90000, 0x100000, 0x123457, CAPACITY - 0x8000, CAPACITY - 0x7fff,
                                         CAPACITY, 0xffffffffu};
    struct FM_PhotoSendPiece piece = {33700000, CAPACITY, CAPACITY, 2 * CAPACITY};
    struct FM_PhotoSendSpan span;

    for (unsigned int i = 0; i < sizeof(sizes) / sizeof(*sizes); ++i)
        for (unsigned int j = 0; j < sizeof(parts) / sizeof(*parts); ++j)
            assert((fetch(sizes[i], parts[j]) == 0) == (sizes[i] <= FIRST));

    /* The header is read again after later pieces replaced the first. */
    assert(!FM_PhotoSendServe(&piece, 0, 0, &span));
    assert(FM_PhotoSendPlan(&piece, 0) && FM_PhotoSendServe(&piece, 0, 0, &span));
    assert(span.offset == 0 && span.length >= 0x100000);
    /* Nothing is loaded, or nothing is there. */
    piece.start = piece.end = 0;
    assert(!FM_PhotoSendServe(&piece, 0, 1, &span));
    assert(!FM_PhotoSendPlan(&piece, piece.size) && !FM_PhotoSendPlan(&piece, 0xffffffffu));
    return 0;
}
