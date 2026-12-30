#ifndef FM_BOOT_PATCH_RESIDENT_H
#define FM_BOOT_PATCH_RESIDENT_H

#include "fm_boot_patch.h"
#include "fm_boot_patch_outcome.h"

#define FM_BOOT_PATCH_RESIDENT_MAGIC 0x52424D46u
#define FM_BOOT_PATCH_RESIDENT_HEADER_SIZE 32u
#define FM_BOOT_PATCH_STATE_FAILED 0xFFFFFFFFu
/* The resident image header. The builder places this object at the facts'
 * resident_address; stage 3 copies the same bytes from the patch file. The
 * outcome record follows the header at FM_BOOT_PATCH_OUTCOME_OFFSET. */
struct fm_boot_patch_resident {
    uint32_t magic;
    uint32_t group_count;
    uint32_t group_offset;
    uint32_t run_offset;
    uint32_t run_count;
    uint32_t blob_offset;
    uint32_t apply_entry;
    uint32_t state;
};

typedef char fm_boot_patch_resident_outcome_offset[
    FM_BOOT_PATCH_OUTCOME_OFFSET == FM_BOOT_PATCH_RESIDENT_HEADER_SIZE ? 1 : -1];

/* Provided by the resident link at resident_address. */
extern struct fm_boot_patch_resident fm_boot_patch_resident;

/* Applies group only when state == group. On a mismatch it records the failure
 * in the outcome record, marks state failed and restarts the camera; later
 * groups then never run.
 *
 * Runs are matched by their addresses against [base, base + length). `access`
 * is added to a run's address to reach its bytes: zero for a once trigger, and
 * for a range trigger the alias bits of the address stock reported, so a block
 * stock has not yet published (and the MPU still denies at its linked address)
 * is checked and written where stock itself wrote it. Nothing can have cached
 * or fetched such a block, so runs reached through an alias need no cache
 * maintenance. */
int32_t fm_boot_patch_apply_group(uint32_t group, uint32_t base, uint32_t length,
                                  uint32_t access);

/* The same apply path with an explicit resident image, for a host test or a
 * caller that already has the resident address in hand. */
int32_t fm_boot_patch_apply_group_at(struct fm_boot_patch_resident *resident,
                                    uint32_t group, uint32_t base, uint32_t length,
                                    uint32_t access);

/* Called as a group's apply starts (finished 0) and once its runs are written
 * (finished 1), for a boot timeline. The library's weak definition does
 * nothing; a processor's resident link may supply one that records the time. */
void fm_boot_patch_group_mark(uint32_t group, uint32_t finished);

#include "fm_boot_patch_cache.h"

#endif
