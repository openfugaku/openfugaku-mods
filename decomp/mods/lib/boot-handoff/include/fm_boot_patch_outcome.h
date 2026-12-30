/* The boot patch's outcome record: what the resident part applied at each
 * boot step, read by the runtime mod once the camera reaches REC.
 *
 * The record sits inside the resident image directly after its 32-byte header,
 * so a copied resident image already carries a valid, all-pending record
 * before any trigger fires. The builder writes the fixed fields, the resident
 * code fills the rest, and the runtime mod reads the whole thing. Header only:
 * nothing here runs. */
#ifndef FM_BOOT_PATCH_OUTCOME_H
#define FM_BOOT_PATCH_OUTCOME_H

#include <stdint.h>

#define FM_BOOT_PATCH_OUTCOME_MAGIC 0x4354554Fu
#define FM_BOOT_PATCH_OUTCOME_VERSION 1u
#define FM_BOOT_PATCH_OUTCOME_GROUPS 12u
#define FM_BOOT_PATCH_OUTCOME_SIZE 64u
/* The record's offset in the resident image, directly after the 32-byte
 * resident header (`fm_boot_patch_resident.h`, `tools/boot_patch/format.py`). */
#define FM_BOOT_PATCH_OUTCOME_OFFSET 32u

enum fm_boot_patch_group_state {
    FM_BOOT_PATCH_GROUP_PENDING = 0,
    FM_BOOT_PATCH_GROUP_APPLIED = 1,
    FM_BOOT_PATCH_GROUP_FAILED = 2
};

enum fm_boot_patch_failure {
    FM_BOOT_PATCH_FAILURE_NONE = 0,
    FM_BOOT_PATCH_FAILURE_CHECK = 1,
    FM_BOOT_PATCH_FAILURE_MEMORY = 2,
    FM_BOOT_PATCH_FAILURE_RESIDENT = 3,
    FM_BOOT_PATCH_FAILURE_ARGUMENT = 4,
    /* A run's stock bytes, kept in the patch only as a CRC-32, differ:
     * `expected` is the stored digest and `found` the computed one. */
    FM_BOOT_PATCH_FAILURE_DIGEST = 5
};

/* Encoded locations in the fixed 64-byte version-1 record. These are
 * firmware coordinates, never pointers in the process reading the record. */
typedef uint32_t FM_BootLocation32;

/* `state` is the number of groups the resident part applied, in order; it
 * equals `group_count` when the boot is fully patched. `run_address`,
 * `trigger_site`, `offset`, `expected`, `found` and `length` describe the run
 * whose bytes stopped the group; a check failure keeps up to four bytes of
 * both the expected and the found data at `offset`. */
struct fm_boot_patch_outcome {
    uint32_t magic;
    uint32_t version;
    uint32_t size;
    uint32_t state;
    uint32_t group_count;
    uint32_t failure;
    uint32_t failed_group;
    FM_BootLocation32 run_address;
    FM_BootLocation32 trigger_site;
    uint32_t offset;
    uint32_t expected;
    uint32_t found;
    uint32_t length;
    uint8_t group_state[FM_BOOT_PATCH_OUTCOME_GROUPS];
};

typedef char fm_boot_patch_outcome_size[
    sizeof(struct fm_boot_patch_outcome) == FM_BOOT_PATCH_OUTCOME_SIZE ? 1 : -1];

#endif
