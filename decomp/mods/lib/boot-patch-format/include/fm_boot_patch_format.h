#ifndef FM_BOOT_PATCH_FORMAT_H
#define FM_BOOT_PATCH_FORMAT_H

#include <stdint.h>

/* FMBPATCH stores locations as little-endian 32-bit words, even when a
 * 64-bit host checks a file against a supplied view of camera memory. */
typedef uint32_t FM_PatchLocation32;
typedef uint32_t FM_PatchWord __attribute__((__may_alias__));
typedef void *(*FM_PatchRead)(FM_PatchLocation32 location, uint32_t length);

#define FM_BOOT_PATCH_HEADER_SIZE 128u
#define FM_BOOT_PATCH_FIRMWARE_ID_SIZE 24u
/* Header flag: the resident blob is stored packed (word LZ) after its head. */
#define FM_BOOT_PATCH_FLAG_RESIDENT_PACKED 1u

enum fm_boot_patch_result {
    FM_BOOT_PATCH_OK = 0,
    FM_BOOT_PATCH_SKIPPED = 1,
    FM_BOOT_PATCH_ERROR_ARGUMENT = -1,
    FM_BOOT_PATCH_ERROR_MAGIC = -2,
    FM_BOOT_PATCH_ERROR_VERSION = -3,
    FM_BOOT_PATCH_ERROR_SIZE = -4,
    FM_BOOT_PATCH_ERROR_CRC = -5,
    FM_BOOT_PATCH_ERROR_ISA = -6,
    FM_BOOT_PATCH_ERROR_FLAGS = -7,
    FM_BOOT_PATCH_ERROR_FIRMWARE = -8,
    FM_BOOT_PATCH_ERROR_TABLE = -9,
    FM_BOOT_PATCH_ERROR_RESIDENT = -10,
    FM_BOOT_PATCH_ERROR_CHECK = -11,
    FM_BOOT_PATCH_ERROR_MEMORY = -12
};

/* Which fixed field the last refusal named, for the caller's boot log. */
enum fm_boot_patch_field {
    FM_BOOT_PATCH_FIELD_NONE = 0,
    FM_BOOT_PATCH_FIELD_MAGIC,
    FM_BOOT_PATCH_FIELD_FORMAT_MAJOR,
    FM_BOOT_PATCH_FIELD_HEADER_SIZE,
    FM_BOOT_PATCH_FIELD_FILE_SIZE,
    FM_BOOT_PATCH_FIELD_CRC,
    FM_BOOT_PATCH_FIELD_ISA,
    FM_BOOT_PATCH_FIELD_FLAGS,
    FM_BOOT_PATCH_FIELD_FIRMWARE_ID,
    FM_BOOT_PATCH_FIELD_TABLE,
    FM_BOOT_PATCH_FIELD_RESIDENT,
    FM_BOOT_PATCH_FIELD_CHECK,
    FM_BOOT_PATCH_FIELD_MEMORY,
    FM_BOOT_PATCH_FIELD_BOOT_FILES
};

/* Parsed layout of one artifact. The file bytes stay owned by the caller. */
struct fm_boot_patch {
    const uint8_t *file;
    uint32_t file_size;
    uint32_t format_major;
    uint32_t format_minor;
    uint32_t check_offset;
    uint32_t check_count;
    uint32_t immediate_offset;
    uint32_t immediate_count;
    uint32_t resident_offset;
    /* resident_size is the part as RAM holds it; the file stores
     * resident_stored_size bytes: the first resident_head_size as they are,
     * then, when packed, resident_literal_size bytes of literal words and the
     * control bytes. Unpacked, all three sizes are resident_size (literal 0). */
    uint32_t resident_size;
    uint32_t resident_stored_size;
    uint32_t resident_head_size;
    uint32_t resident_literal_size;
    FM_PatchLocation32 resident_address;
    /* The resident part's own tables, for the caller's boot log. */
    uint32_t group_count;
    uint32_t run_count;
    uint32_t blob_offset;
    uint32_t blob_size;
    /* The boot-file directory in the file (size 0: none) and its RAM address. */
    uint32_t boot_files_offset;
    uint32_t boot_files_size;
    FM_PatchLocation32 boot_files_address;
    /* What the last refusal compared, for the caller's boot log. `field` is
     * an fm_boot_patch_field; `expected` and `found` hold a numeric field's
     * value, or up to four bytes of a check's first differing offset. */
    uint32_t error_field;
    uint32_t error_expected;
    uint32_t error_found;
    FM_PatchLocation32 error_address;
    uint32_t error_offset;
    uint32_t error_length;
};

/* The whole-file CRC (IEEE, over every byte after the header) of the first
 * `length` file bytes, so a reader can check each part while the next one
 * is read. */
struct fm_boot_patch_crc {
    uint32_t length;
    uint32_t value;
};

/* Run flags. A run's stock bytes longer than one instruction are not kept in
 * the patch: old_offset then names their 4-byte CRC-32 instead. */
#define FM_BOOT_PATCH_RUN_EXECUTABLE 1u
#define FM_BOOT_PATCH_RUN_OLD_CRC32 2u
#define FM_BOOT_PATCH_RUN_UNCHECKED 4u
/* Load-time runs only: zero the range; the run carries no bytes. */
#define FM_BOOT_PATCH_RUN_ZERO 8u
/* Resident runs only: no bytes; once the group's other runs are written, the
 * apply calls the run's address as void (*)(void). */
#define FM_BOOT_PATCH_RUN_CALL 16u

#define FM_FORMAT_CHECK_ENTRY_SIZE 12u
#define FM_FORMAT_RUN_ENTRY_SIZE 20u
#define FM_FORMAT_GROUP_ENTRY_SIZE 12u
#define FM_FORMAT_RESIDENT_HEADER_SIZE 32u

/* Zero before the first use. Reuse the same table across partial reads,
 * whole-file validation and the release directory checks. */
typedef struct { uint32_t slices[4][256]; } FM_PatchCrcTable;

void FM_BootFormat_start(FM_PatchCrcTable *table, struct fm_boot_patch_crc *crc);
void FM_BootFormat_feed(const FM_PatchCrcTable *table, struct fm_boot_patch_crc *crc,
                        const void *data, uint32_t length);
uint32_t FM_BootFormat_bytes(FM_PatchCrcTable *table, const void *data, uint32_t length);
int32_t FM_BootFormat_parse(FM_PatchCrcTable *table, const void *file, uint32_t size,
                            const char *firmware_id, const struct fm_boot_patch_crc *crc,
                            struct fm_boot_patch *patch);
int32_t FM_BootFormat_verify(struct fm_boot_patch *patch, FM_PatchRead read);
int32_t FM_BootFormat_unpack(FM_PatchWord *out, uint32_t out_words, const FM_PatchWord *literal,
                             uint32_t literal_words, const uint8_t *control, uint32_t control_size);

#endif
