/* A file staged in DRAM by the X-Processor 5 SD boot v2 loader
 * (firmware/x-processor-5/sd-boot-v2-loader, SDB2_FLAG_STAGE): the loader
 * reads the file from the SD card before the firmware starts, while the
 * card is its alone, and leaves this descriptor and then the file's bytes at
 * an address both sides know.
 *
 * The firmware that starts next knows nothing about that memory, so the
 * copy is only a candidate. The reader checks the descriptor
 * (FM_Xp5StagedFile_check) and then the file's own checksum, and reads the
 * SD card itself when either fails. */
#ifndef FM_XP5_STAGED_FILE_H
#define FM_XP5_STAGED_FILE_H

#include <stdint.h>

/* The bytes "FMSG". */
#define FM_XP5_STAGED_FILE_MAGIC ((uint32_t)'F' | (uint32_t)'M' << 8 | (uint32_t)'S' << 16 | (uint32_t)'G' << 24)
#define FM_XP5_STAGED_FILE_VERSION 1u

/* `capacity` counts this descriptor and the bytes behind it; `complement`
 * is ~length; `sum` is FM_Xp5StagedFile_sum over the file's 32-bit words in
 * order from 0, the last one padded with zero bytes. The loader clears
 * `magic` before it reads the file and writes it last: a file that is
 * missing, empty, too large or not read to its end leaves it zero. */
struct FM_Xp5StagedFile {
    uint32_t magic, version, length, sum, capacity, complement, reserved[2];
};
_Static_assert(sizeof(struct FM_Xp5StagedFile) == 32, "staged file descriptor");

static inline uint32_t FM_Xp5StagedFile_sum(uint32_t sum, uint32_t word)
{
    return (sum << 1 | sum >> 31) + word;
}

enum FM_Xp5StagedFileResult {
    FM_XP5_STAGED_FILE_OK,
    FM_XP5_STAGED_FILE_ABSENT,      /* no magic: nothing was staged */
    FM_XP5_STAGED_FILE_DESCRIPTOR,  /* a version, length or capacity that cannot be */
    FM_XP5_STAGED_FILE_SUM,         /* the bytes are not the ones the loader read */
};

/* Check the descriptor at `staged`, an address of at least 4-byte alignment
 * with `capacity` readable bytes, and the sum of the bytes behind it. On
 * OK `*bytes` and `*length` name the file. Only reads. */
enum FM_Xp5StagedFileResult FM_Xp5StagedFile_check(const void *staged, uint32_t capacity,
                                                   const uint8_t **bytes, uint32_t *length);

#endif
