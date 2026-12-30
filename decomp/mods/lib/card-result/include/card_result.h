#ifndef CARD_RESULT_H
#define CARD_RESULT_H

#include <stdint.h>
#include "x70_fatfs.h"

/* Every sector of a fresh result file is this magic, its little-endian
 * sector index, then CARD_RESULT_FILL in bytes 12-511. A written sector may
 * start with the same magic (a header does), so the whole sector is checked. */
#define CARD_RESULT_MAGIC "FFRSLT1"
#define CARD_RESULT_FILL 0xa5u

enum card_result_status {
    CARD_RESULT_OK = 0,
    CARD_RESULT_SIZE = -20,      /* missing, wrong size or not whole sectors */
    CARD_RESULT_PATTERN = -21,   /* target sector lacks its fresh pattern */
    CARD_RESULT_HEADER = -22,    /* sector 0 is neither fresh nor our header */
    CARD_RESULT_FULL = -23,      /* no sector left in the file */
    CARD_RESULT_READBACK = -24,  /* the card returned different bytes */
};

/* Write one 512-byte sector and wait until the card has programmed it. */
typedef int (*card_result_write_fn)(void *context, uint32_t lba, const uint8_t data[512]);

struct card_result_file {
    const struct x70_fatfs *volume;
    card_result_write_fn write;
    void *context;
    FIL cursor;
    uint32_t sectors, next, extent_lba, extent_left;
    uint32_t header_lba, header_crc, header_written;
};

/* Open a file on the mounted volume by its FatFs short path and require
 * exactly bytes, a whole number of sectors of at least two. Sector 0 must be
 * fresh. */
int card_result_open(struct card_result_file *file, const struct x70_fatfs *volume,
                     const char *path, uint32_t bytes, card_result_write_fn write,
                     void *context, uint8_t scratch[512]);

/* Rewrite sector 0. The first write requires the fresh pattern; later writes
 * require the previous header's bytes. The sector is read back. */
int card_result_write_header(struct card_result_file *file, const uint8_t header[512],
                             uint8_t scratch[512]);

/* Write the next data sector, starting at index 1, after checking its fresh
 * pattern. The sector is read back. Returns the written index in *index. */
int card_result_append(struct card_result_file *file, const uint8_t data[512],
                       uint32_t *index, uint8_t scratch[512]);

#endif
