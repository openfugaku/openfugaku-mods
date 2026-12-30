#ifndef FM_BOOT_PATCH_H
#define FM_BOOT_PATCH_H

#include "fm_boot_patch_format.h"

void fm_boot_patch_crc_start(struct fm_boot_patch_crc *crc);
/* Feeds the next `length` file bytes, starting at file offset crc->length. */
void fm_boot_patch_crc_feed(struct fm_boot_patch_crc *crc, const void *bytes,
                            uint32_t length);
/* IEEE CRC32 of all bytes, including any header. Reuses the same tables. */
uint32_t fm_boot_patch_crc_bytes(const void *data, uint32_t length);

/* Validates every fixed field, bound and table before stage 3 writes RAM.
 * `crc` may carry the CRC of a prefix of `file` fed while it was read, or be
 * null; the rest is fed here. */
int32_t fm_boot_patch_parse(const void *file, uint32_t size,
                            const char *firmware_id,
                            const struct fm_boot_patch_crc *crc,
                            struct fm_boot_patch *patch);

/* Compares every check entry with RAM. No write happens on failure. On a
 * mismatch the first differing offset and its expected and found bytes are
 * recorded in the patch's error fields. */
int32_t fm_boot_patch_verify(struct fm_boot_patch *patch);

/* Copies the resident part to resident_address, decoding a packed blob, and
 * maintains its cache. A packed part decodes in place when resident_address
 * is at or below its stored bytes; it refuses rather than overwrite input it
 * has not read. */
int32_t fm_boot_patch_copy_resident(const struct fm_boot_patch *patch);

/* Writes the immediate runs. The caller has already run the checks. */
int32_t fm_boot_patch_apply_immediate(const struct fm_boot_patch *patch);

/* Stage 3 step 3 and 4: verify, copy the resident part, apply immediates. */
int32_t fm_boot_patch_install(struct fm_boot_patch *patch);

#endif
