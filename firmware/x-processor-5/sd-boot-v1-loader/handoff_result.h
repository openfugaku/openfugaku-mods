#ifndef SETUP_SD_HANDOFF_RESULT_H
#define SETUP_SD_HANDOFF_RESULT_H
#include <stddef.h>
#include <stdint.h>

/* Stop 5 writes its reads into FFRESULT.BIN (card-result library).
 * Sector 0 is this header, sectors 1-2 echo the request, and each range's
 * words start on their own sector from sector 3, zero-padded. */
#define HANDOFF_RESULT_NAME "FFRESULT.BIN"
#define HANDOFF_RESULT_VERSION 1u
#define HANDOFF_RESULT_RANGES 64u
#define HANDOFF_RESULT_ECHO_SECTOR 1u
#define HANDOFF_RESULT_DATA_SECTOR 3u

enum handoff_result_stage {
    HANDOFF_RESULT_OPENED = 1,  /* header written */
    HANDOFF_RESULT_ECHOED = 2,  /* request echo written; ranges follow */
    HANDOFF_RESULT_DONE = 3,    /* every range written and read back */
};

struct handoff_result_header {
    char magic[8];
    uint32_t index, version, stage;
    int32_t error;
    uint32_t flags, range_count;
    /* Before range k is read, completed = current = k; at the end both equal
     * range_count. A hang leaves the range that was being read. */
    uint32_t completed, current, ocr, rca;
    uint64_t capacity, image_bytes;
    uint32_t image_crc32, reserved0;
    uint64_t current_el, sctlr;
    uint32_t arrivals[4];
    uint32_t range_crc32[HANDOFF_RESULT_RANGES];
    uint8_t reserved[148];
    uint32_t crc32;
};
#define HANDOFF_RESULT_COMPLETE 1u

struct handoff_result_echo {
    uint64_t address;
    uint32_t words, first_sector;
};

_Static_assert(sizeof(struct handoff_result_header) == 512, "result header ABI");
_Static_assert(offsetof(struct handoff_result_header, completed) == 32, "progress ABI");
_Static_assert(offsetof(struct handoff_result_header, capacity) == 48, "card ABI");
_Static_assert(offsetof(struct handoff_result_header, current_el) == 72, "state ABI");
_Static_assert(offsetof(struct handoff_result_header, arrivals) == 88, "arrival ABI");
_Static_assert(offsetof(struct handoff_result_header, range_crc32) == 104, "range CRC ABI");
_Static_assert(offsetof(struct handoff_result_header, crc32) == 508, "header CRC ABI");
_Static_assert(sizeof(struct handoff_result_echo) * HANDOFF_RESULT_RANGES ==
               512 * (HANDOFF_RESULT_DATA_SECTOR - HANDOFF_RESULT_ECHO_SECTOR), "echo ABI");
#endif
