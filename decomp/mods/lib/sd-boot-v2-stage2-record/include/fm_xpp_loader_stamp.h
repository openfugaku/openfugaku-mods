#ifndef FM_XPP_LOADER_STAMP_H
#define FM_XPP_LOADER_STAMP_H

#include "x70_ota_stage2.h"

#define FM_XPP_LOADER_STAMP_MAGIC 0x31534658u /* XFS1 */
#define FM_XPP_LOADER_STAMP_OFFSET FM_STAGE2_RECORD_BYTES
#define FM_XPP_LOADER_FILE_LIMIT 0x20000u
#define FM_XPP_LOADER_SECTOR_BYTES 512u

/* Current loader's file identity, directly after the common release record. */
struct fm_xpp_loader_stamp {
    unsigned int magic;
    unsigned int bytes;
    unsigned int crc32;
    unsigned int release_check;
    unsigned int check;
};

_Static_assert(FM_XPP_LOADER_STAMP_OFFSET + sizeof(struct fm_xpp_loader_stamp) == 64,
               "XPP loader stamp must fit in the release record cache line");

static inline unsigned int fm_xpp_loader_stamp_check(unsigned int bytes, unsigned int crc32,
                                                     unsigned int release_check)
{
    unsigned int check = (FM_XPP_LOADER_STAMP_MAGIC ^ bytes) * 16777619u;
    check = (check ^ crc32) * 16777619u;
    return (check ^ release_check) * 16777619u;
}

static inline int fm_xpp_loader_size_valid(unsigned int bytes)
{
    return bytes > FM_XPP_LOADER_FILE_LIMIT / 2u && bytes <= FM_XPP_LOADER_FILE_LIMIT &&
           bytes % FM_XPP_LOADER_SECTOR_BYTES == 0;
}

#endif
