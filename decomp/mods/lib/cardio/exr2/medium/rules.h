/* Is this still the SD card that was mounted before? Pure rules (medium.c). */
#ifndef FM_CARDIO_MEDIUM_RULES_H
#define FM_CARDIO_MEDIUM_RULES_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "../../include/fm_cardio_folder.h"

/* The SD driver stores a zero byte, then CID bits 127..8, so byte 1 is the
 * manufacturer ID, which no real SD card has as 0. */
struct FM_CardioIdentity { uint32_t words[4]; };

static inline bool FM_CardioIdentity_known(const struct FM_CardioIdentity *identity)
{
    return ((const unsigned char *)identity->words)[1] != 0;
}

/* An identity that could not be read is not equal to anything. */
static inline bool FM_CardioIdentity_same(const struct FM_CardioIdentity *a, const struct FM_CardioIdentity *b)
{
    return FM_CardioIdentity_known(a) && FM_CardioIdentity_known(b) && !memcmp(a, b, sizeof *a);
}

struct FM_CardioStamp {
    uint32_t files, sum, bytes;         /* bytes: of the last file */
    bool timeless;                      /* a file whose write time could not be read */
};

static inline uint32_t FM_CardioStamp_mix(uint32_t hash, uint32_t value)
{
    int i;
    for (i = 0; i < 4; i++, value >>= 8) hash = (hash ^ (value & 0xffu)) * 16777619u;
    return hash;
}

/* The order of a listing does not matter. */
static inline void FM_CardioStamp_add(struct FM_CardioStamp *stamp, const char *name, uint32_t bytes,
                                      uint32_t written)
{
    uint32_t hash = 2166136261u;
    while (*name) hash = (hash ^ (unsigned char)*name++) * 16777619u;
    hash = FM_CardioStamp_mix(FM_CardioStamp_mix(hash, bytes), written);
    hash ^= hash >> 15;
    stamp->sum += hash * 2654435761u;
    stamp->files++;
    stamp->bytes = bytes;
    if (!written) stamp->timeless = true;
}

/* FM_CardioFolder.stamp */
enum { FM_CARDIO_STAMP_UNKNOWN, FM_CARDIO_STAMP_KNOWN, FM_CARDIO_STAMP_UNREADABLE };

static inline bool FM_CardioStamp_matches(const struct FM_CardioStamp *stamp, const struct FM_CardioFolder *folder)
{
    return folder->stamp == FM_CARDIO_STAMP_KNOWN && !stamp->timeless && stamp->files == folder->files && stamp->sum == folder->sum;
}

/* Stock writes sectors in order from the start and stores the size and the
 * write time when it closes the file (fs_write_file_chunks,
 * fs_close_file_state): each sector is new up to some point and old after it. */
#define FM_CARDIO_SECTOR 512u
/* The file is read in parts of a sector, in order: a part takes a quarter of
 * the permanent memory. The rule stays the sector's. */
#define FM_CARDIO_CONTENT_PART 128u
struct FM_CardioContentScan {
    uint32_t offset;
    bool old;                           /* this sector and the rest are the old text */
    bool new_only;                      /* a part of this sector is in the new text alone */
};

static inline bool FM_CardioContent_part(const char *part, const char *text, uint32_t length, uint32_t offset,
                                         uint32_t bytes)
{
    return offset <= length && bytes <= length - offset && !memcmp(part, text + offset, bytes);
}

static inline bool FM_CardioContent_accepts(struct FM_CardioContentScan *scan, const struct FM_CardioFileContent *content,
                                            const char *part, uint32_t bytes)
{
    const bool in_new = FM_CardioContent_part(part, content->data, content->length, scan->offset, bytes);
    const bool in_old = FM_CardioContent_part(part, content->previous, content->previous_length, scan->offset, bytes);
    if (scan->offset % FM_CARDIO_SECTOR == 0) scan->new_only = false;
    if (!scan->old && !in_new) {
        if (scan->new_only) return false;       /* one sector is not of both texts */
        scan->old = true;
    }
    if (scan->old && !in_old) return false;
    if (!in_old) scan->new_only = true;
    scan->offset += bytes;
    return true;
}

#endif
