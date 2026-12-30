/* Expands packed GVFF artwork (include/fm_packed_artwork.h) batch by batch. */
#include "include/fm_packed_artwork.h"
#include <string.h>

enum {
    GVFF_MAGIC = 0x46465647u,
    GVFF_HEADER_BYTES = 56,
    GVFF_PAINT_BYTES = 36,
    HEADER_PACKED = 1, HEADER_PATHS = 5, HEADER_PAINTS = 6, HEADER_RAMPS = 7,
    RECORD_RULE = 6, RECORD_SEGMENTS = 11, RECORD_COORDINATES = 12,
    EVEN_ODD = 0x1900, NON_ZERO = 0x1901
};

const struct FM_PackedArtwork *FM_PackedArtwork_find(const void *resource)
{
    const uint32_t *header = resource;
    if (!header || header[0] != GVFF_MAGIC || header[HEADER_PACKED] != FM_PACKED_ARTWORK_MAGIC ||
        header[HEADER_PATHS] || header[HEADER_RAMPS]) return 0;
    return (const void *)((const unsigned char *)resource + GVFF_HEADER_BYTES +
                          header[HEADER_PAINTS] * GVFF_PAINT_BYTES);
}

int FM_PackedArtwork_open(struct FM_PackedArtworkReader *reader, const void *resource)
{
    const struct FM_PackedArtwork *packed = FM_PackedArtwork_find(resource);
    if (!packed) return 0;
    *reader = (struct FM_PackedArtworkReader){
        .resource = resource, .packed = packed,
        .cursor = (const unsigned char *)(packed + 1), .remaining = packed->path_count};
    return 1;
}

static unsigned int read_number(const unsigned char **cursor)
{
    unsigned int value = 0, shift = 0, byte;
    do {
        byte = *(*cursor)++;
        value |= (byte & 0x7fu) << shift;
        shift += 7;
    } while (byte & 0x80u);
    return value;
}

static int read_step(const unsigned char **cursor)
{
    const unsigned int value = read_number(cursor);
    return (int)(value >> 1) ^ -(int)(value & 1u);
}

unsigned int FM_PackedArtwork_next(struct FM_PackedArtworkReader *reader,
                                   void *buffer, unsigned int capacity)
{
    static const unsigned char segment[4] = {0, 2, 4, 12}, points[4] = {0, 1, 1, 3};
    const struct FM_PackedArtwork *packed = reader->packed;
    const unsigned int opening = (unsigned int)((const unsigned char *)packed -
                                                (const unsigned char *)reader->resource);
    unsigned int used = opening, paths = 0;

    if (capacity < packed->batch_bytes) return 0;
    memcpy(buffer, reader->resource, opening);
    for (; reader->remaining; --reader->remaining, ++paths) {
        const unsigned char *cursor = reader->cursor, *kinds;
        const unsigned int head = read_number(&cursor), count = head >> 1;
        /* Stock reads a padding word even after an aligned segment count. */
        const unsigned int segment_bytes = (count & ~3u) + 4u;
        unsigned int i, total = 0, bytes;
        uint32_t *record;
        unsigned char *segments;
        float *out;

        kinds = cursor;
        for (i = 0; i < count; ++i) total += points[kinds[i / 4] >> (i % 4) * 2 & 3];
        bytes = sizeof packed->record + segment_bytes + total * 2u * sizeof(float);
        if (bytes > capacity - used) break;
        record = (void *)((unsigned char *)buffer + used);
        memcpy(record, packed->record, sizeof packed->record);
        record[RECORD_RULE] = head & 1u ? EVEN_ODD : NON_ZERO;
        record[RECORD_SEGMENTS] = count;
        record[RECORD_COORDINATES] = total * 2u * sizeof(float);
        segments = (unsigned char *)record + sizeof packed->record;
        memset(segments + (count & ~3u), 0, 4);
        for (i = 0; i < count; ++i) segments[i] = segment[kinds[i / 4] >> (i % 4) * 2 & 3];
        out = (void *)(segments + segment_bytes);
        cursor += (count + 3u) / 4u;
        for (i = 0; i < total; ++i) {
            reader->x += read_step(&cursor);
            reader->y += read_step(&cursor);
            *out++ = (float)reader->x * packed->step_x;
            *out++ = (float)reader->y * packed->step_y;
        }
        reader->cursor = cursor;
        used += bytes;
    }
    ((uint32_t *)buffer)[HEADER_PACKED] = 0;
    ((uint32_t *)buffer)[HEADER_PATHS] = paths;
    return paths;
}
