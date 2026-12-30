/* X-Processor 5 SD boot v2: the loader on the SD card copies the
 * installed firmware's header and setup from serial NOR, runs them, reads FUJIMOD.BIN and
 * redirects the reset stage's section 4 load to a stub that patches the loaded section in RAM.
 * Nothing here writes internal flash. Every body fact arrives in `sdb2_binding`. */
#ifndef XP5_SD_BOOT_V2_H
#define XP5_SD_BOOT_V2_H
#include <stddef.h>
#include <stdint.h>
#include "flash_boot.h"
#include "fm_xp5_staged_file.h"

#define SDB2_BINDING_ABI 1
#define SDB2_HEADER_SIZE 0x800u
#define SDB2_HEADER_OPERATIONS 253u
#define SDB2_FILE_VERSION 1u
#define SDB2_LIST_MAGIC 0x4c504d46u /* 'FMPL' */
/* The stub shows its result on the status lamp: three orange blinks when the list is applied,
 * three red blinks when it is refused. */
#define SDB2_FLAG_LAMP 1u
/* The file ends with a stage table (struct sdb2_stage_table): files the loader copies from the SD
 * card into DRAM before the firmware starts, for the resident image to use without the card.
 * Only a loader built with SDB2_STAGE_FILES accepts the flag. */
#define SDB2_FLAG_STAGE 2u
#define SDB2_STAGE_REQUESTS 4u
/* Words of the setup's delay routine the stub compares before calling it. */
#define SDB2_DELAY_CHECK_WORDS 16u

/* Filled by the packager. All u64 so the packing is the field order. */
struct sdb2_binding {
    uint64_t abi;
    struct xp5_flash_boot flash;
    uint64_t pins[12];                /* six address, value pairs */
    uint64_t lamp_pio, lamp_clock, lamp_clock_mask, lamp_reset, lamp_reset_mask;
    uint64_t lamp_green, lamp_red, lamp_pin;
    uint64_t header_copy, header_crc32;          /* where the ROM keeps the header */
    uint64_t setup_flash_offset, setup_base, setup_size, setup_crc32;
    uint64_t setup_limit;             /* first address the setup copy must not reach */
    uint64_t initializer_call, initializer_call_word, initializer, delay;
    uint64_t reset_base, reset_size, reset_crc32;
    uint64_t call_site, call_word, decode;       /* offsets from reset_base */
    uint64_t padding_offset, padding_size;
    uint64_t section4_address, section4_size;
    uint64_t window_address, window_size;        /* the body's resident mod region */
    uint64_t staging_address, staging_size;      /* DRAM free until the reset stage runs */
    uint64_t poll_limit, startup_ms;
    char firmware_id[32];             /* NUL padded */
};

/* FUJIMOD.BIN: this header, `region_bytes` of resident image, then `word_count` words, then with
 * SDB2_FLAG_STAGE a stage table. */
struct sdb2_file {
    char magic[8];                    /* "FMSDB2\0\0" */
    uint32_t version;
    uint32_t crc32;                   /* of the whole file with this field zero */
    uint32_t file_bytes, region_bytes, word_count, flags;   /* SDB2_FLAG_* */
    uint64_t region_address;
    char firmware_id[32];
};
struct sdb2_word {
    uint32_t address, old, value;
};
/* One file to stage: `path` (NUL padded, from the card's root) goes to DRAM at `address`, a
 * struct FM_Xp5StagedFile and then the file's bytes, `capacity` bytes for both. */
struct sdb2_stage_request {
    uint32_t address, capacity;
    char path[32];
};
struct sdb2_stage_table {
    uint32_t count, reserved;
    struct sdb2_stage_request requests[];
};
/* What the loader leaves at a request's address is lib/xp5-staged-file's descriptor
 * (struct FM_Xp5StagedFile), the layout its reader checks. */
/* The stub's patch list, at the top of the resident window. `status` is written by the stub. */
struct sdb2_list {
    uint32_t magic, count, crc32, status;
    struct sdb2_word words[];
};
enum { SDB2_LIST_PENDING = 0, SDB2_LIST_APPLIED = 1, SDB2_LIST_REFUSED = 2 };

_Static_assert(sizeof(struct sdb2_binding) == 58 * 8, "binding ABI");
_Static_assert(sizeof(struct sdb2_file) == 72, "file ABI");
_Static_assert(sizeof(struct sdb2_word) == 12 && sizeof(struct sdb2_list) == 16, "list ABI");
_Static_assert(sizeof(struct sdb2_stage_request) == 40 && sizeof(struct sdb2_stage_table) == 8,
               "stage ABI");

/* Refusals of the FUJIMOD.BIN load and install; each is a count of red blinks. */
enum sdb2_error {
    SDB2_OK = 0,
    SDB2_CARD,           /* SD card or filesystem */
    SDB2_FILE,           /* no FUJIMOD.BIN, a wrong length or a short read */
    SDB2_FORMAT,         /* magic, version, sizes or CRC-32 */
    SDB2_FIRMWARE,       /* built for another firmware */
    SDB2_REGION,         /* resident image or patch list outside the window */
    SDB2_WORDS,          /* a word unaligned, out of order or outside section 4 */
    SDB2_RESET,          /* the reset stage in RAM is not the expected one */
    SDB2_BINDING,        /* the packager's binding is inconsistent */
    SDB2_STAGE,          /* a stage table of another size, or a request outside free DRAM */
};

extern volatile struct sdb2_binding sdb2_binding;

/* sdb2_stock.c: copy and check header and setup. 0: the expected firmware, initializer call
 * redirected to `redirect`; 1: another firmware, copied unchanged (a stock start);
 * negative: no usable setup. */
int sdb2_copy_stock(const struct sdb2_binding *binding, uintptr_t redirect);
/* sdb2_install.c: check the staged FUJIMOD.BIN and the reset stage, then install. Nothing
 * outside the staging buffer is written unless every check passes. */
int sdb2_install(const struct sdb2_binding *binding, const uint8_t *file, uint64_t length);
/* With SDB2_STAGE_FILES: the stage table of a FUJIMOD.BIN that sdb2_install accepted, or 0. */
const struct sdb2_stage_table *sdb2_stage_table(const uint8_t *file);

/* The card start, by the source a build compiles: sdb2_card_cold.c (the board sequence from the
 * binding) or sdb2_card_inherited.c (the host as the boot ROM left it, the X-E5). 0 once the
 * card answers; `delay` waits milliseconds. */
struct sd_card;
int sdb2_card_start(struct sd_card *card, void (*delay)(void *context, uint32_t milliseconds));

/* sdb2_load.c: read FUJIMOD.BIN and install it. Every failure returns to a stock start. */
void sdb2_load(void);
/* entry.S: stands in for the bootstrap's initializer call. */
void sdb2_initialize(void);
/* sdb2_lamp.c */
void sdb2_lamp_prepare(const struct sdb2_binding *binding);
void sdb2_lamp(const struct sdb2_binding *binding, int green, int red);

/* stub.S */
extern const uint8_t sdb2_stub[], sdb2_stub_literals[], sdb2_stub_end[];
struct sdb2_stub_literals {
    uint64_t decode, call_site, list, section_first, section_last;
    uint64_t lamp_pio, delay;
    uint32_t call_word, max_count;
    uint32_t flags, delay_sum, lamp_green, lamp_red, lamp_pin, reserved;
};
_Static_assert(sizeof(struct sdb2_stub_literals) == 88, "stub literal ABI");

/* Aligned accesses that are also valid at physical address zero, where RAM 0 is. */
static inline uint32_t sdb2_load32(uintptr_t at)
{
    uint32_t value;
    __asm__ volatile("ldr %w0, [%1]" : "=r"(value) : "r"(at) : "memory");
    return value;
}
static inline void sdb2_store32(uintptr_t at, uint32_t value)
{
    __asm__ volatile("str %w0, [%1]" : : "r"(value), "r"(at) : "memory");
}
/* Make written code and data visible to instruction fetch on every core. */
static inline void sdb2_publish(uintptr_t at, uint64_t bytes)
{
    for (uintptr_t line = at & ~(uintptr_t)63; line < at + bytes; line += 64)
        __asm__ volatile("dc cvac, %0" : : "r"(line) : "memory");
    __asm__ volatile("dsb sy\n\tic ialluis\n\tdsb sy\n\tisb" : : : "memory");
}
#endif
