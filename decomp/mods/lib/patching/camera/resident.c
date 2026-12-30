#include "../include/fm_boot_patch_resident.h"
#include "fm_boot_patch_cache.h"
#include "fm_boot_patch_outcome.h"
#include "fm_word_access.h"

#include "private/memory.h"
#include "private/crc32.h"
#include "fm_camera_restart.h"

#define GROUP_ENTRY_SIZE 12u
#define RUN_ENTRY_SIZE 20u
#define CHECK_BYTES 4u

/* The resident link supplies a strong definition at the facts'
 * resident_address. This weak definition keeps an ordinary stage-3 link that
 * never references the apply entry complete. */
__attribute__((weak)) struct fm_boot_patch_resident fm_boot_patch_resident;

__attribute__((weak)) void fm_boot_patch_group_mark(uint32_t group, uint32_t finished)
{
    (void)group;
    (void)finished;
}

/* Word access for runs whose RAM and blob bytes share word alignment; the
 * builder aligns blob entries to their run's address, so only an unaligned
 * run, or the bytes past its last whole word, take the byte path. */
typedef uint32_t __attribute__((may_alias)) alias_word;

static int words_aligned(const void *first, const void *second)
{
    return (((uintptr_t)first | (uintptr_t)second) & 3u) == 0u;
}

/* The offset of the first byte that differs, or length when none does. */
static uint32_t first_difference(const uint8_t *memory, const uint8_t *expected,
                                 uint32_t length)
{
    uint32_t byte = 0;
    if (words_aligned(memory, expected)) {
        const alias_word *found = (const alias_word *)memory;
        const alias_word *wanted = (const alias_word *)expected;
        uint32_t words = length / 4u;
        while (byte / 4u < words && found[byte / 4u] == wanted[byte / 4u])
            byte += 4u;
    }
    for (; byte < length; byte++)
        if (memory[byte] != expected[byte])
            break;
    return byte;
}

static void copy_run(uint8_t *to, const uint8_t *from, uint32_t length)
{
    if (words_aligned(to, from)) {
        alias_word *out = (alias_word *)to;
        const alias_word *in = (const alias_word *)from;
        uint32_t words = length / 4u;
        for (; words >= 8u; words -= 8u, out += 8, in += 8) {
            uint32_t a = in[0], b = in[1], c = in[2], d = in[3];
            uint32_t e = in[4], f = in[5], g = in[6], h = in[7];
            out[0] = a; out[1] = b; out[2] = c; out[3] = d;
            out[4] = e; out[5] = f; out[6] = g; out[7] = h;
        }
        for (; words; words--)
            *out++ = *in++;
        to = (uint8_t *)out;
        from = (const uint8_t *)in;
        length &= 3u;
    }
    while (length--)
        *to++ = *from++;
}

/* The outcome record the builder places directly after the resident header;
 * the runtime mod reads it once the camera reaches REC. */
static struct fm_boot_patch_outcome *outcome_of(struct fm_boot_patch_resident *resident)
{
    return (struct fm_boot_patch_outcome *)
        ((uint8_t *)resident + FM_BOOT_PATCH_OUTCOME_OFFSET);
}

/* Up to four bytes as a little-endian word, for the outcome record. */
static uint32_t leading_word(const uint8_t *bytes, uint32_t count)
{
    uint32_t value = 0;
    uint32_t index;
    for (index = 0; index < CHECK_BYTES; index++)
        if (index < count)
            value |= (uint32_t)bytes[index] << (8u * index);
    return value;
}

/* A run is eligible only when the complete run fits the reported range.
 * Subtraction avoids wrapping base + length at the end of the address space. */
static int eligible(uint32_t address, uint32_t size, uint32_t base, uint32_t length)
{
    uint32_t offset;
    if (address < base)
        return 0;
    offset = address - base;
    return offset <= length && size <= length - offset;
}

/* The boot cannot apply the group, so it is not a FujiMod boot: mark the
 * resident state failed and restart the camera at once. The counted attempt
 * in STATE.JSN is what stage 2 reads; the resident part cannot use the card,
 * so the outcome record is the only account of the failure, and a host or
 * emulator run is what reads it. `run` is the run that stopped the group, or
 * null when the header itself is not trustworthy. */
static void fail(struct fm_boot_patch_resident *resident, uint32_t group,
                 uint32_t failure, const uint8_t *run, uint32_t offset,
                 uint32_t access)
    __attribute__((noreturn));

static void fail(struct fm_boot_patch_resident *resident, uint32_t group,
                 uint32_t failure, const uint8_t *run, uint32_t offset,
                 uint32_t access)
{
    uint8_t *base = (uint8_t *)resident;
    struct fm_boot_patch_outcome *record = outcome_of(resident);

    resident->state = FM_BOOT_PATCH_STATE_FAILED;
    record->state = resident->state;
    record->failure = failure;
    record->failed_group = group;
    if (group < FM_BOOT_PATCH_OUTCOME_GROUPS)
        record->group_state[group] = FM_BOOT_PATCH_GROUP_FAILED;
    if (run) {
        uint32_t length = FM_readLe32(run + 4);
        uint32_t count = length - offset < CHECK_BYTES ? length - offset : CHECK_BYTES;
        const uint8_t *memory = (const uint8_t *)fm_boot_patch_memory(FM_readLe32(run) + access,
                                                                       length);
        record->trigger_site = FM_readLe32(base + resident->group_offset +
                                     group * GROUP_ENTRY_SIZE + 8u);
        record->run_address = FM_readLe32(run);
        record->length = length;
        record->offset = offset;
        if (memory) {
            record->expected = leading_word(
                base + resident->blob_offset + FM_readLe32(run + 8) + offset, count);
            record->found = leading_word(memory + offset, count);
        }
    }
    fm_camera_restart();
}

int32_t fm_boot_patch_apply_group_at(struct fm_boot_patch_resident *resident,
                                    uint32_t group, uint32_t range_base,
                                    uint32_t range_length, uint32_t access)
{
    uint8_t *base = (uint8_t *)resident;
    struct fm_boot_patch_outcome *record;
    uint8_t *bitmap;
    const uint8_t *blob;
    const uint8_t *group_entry;
    uint32_t first_run;
    uint32_t group_runs;
    uint32_t index;
    uint32_t remaining = 0;

    if (!resident)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    if (FM_readLe32(base) != FM_BOOT_PATCH_RESIDENT_MAGIC)
        fail(resident, group, FM_BOOT_PATCH_FAILURE_RESIDENT, 0, 0, 0);
    if (resident->state != group)
        return FM_BOOT_PATCH_SKIPPED;
    if (group >= resident->group_count)
        fail(resident, group, FM_BOOT_PATCH_FAILURE_ARGUMENT, 0, 0, 0);
    record = outcome_of(resident);
    group_entry = base + resident->group_offset + group * GROUP_ENTRY_SIZE;
    first_run = FM_readLe32(group_entry);
    group_runs = FM_readLe32(group_entry + 4);
    blob = base + resident->blob_offset;
    bitmap = base + resident->run_offset + resident->run_count * RUN_ENTRY_SIZE;
    fm_boot_patch_group_mark(group, 0u);

    /* Check all eligible, unapplied runs before changing any of them. */
    for (index = 0; index < group_runs; index++) {
        uint32_t run = first_run + index;
        const uint8_t *entry = base + resident->run_offset + run * RUN_ENTRY_SIZE;
        uint32_t address = FM_readLe32(entry);
        uint32_t length = FM_readLe32(entry + 4);
        uint32_t old_offset = FM_readLe32(entry + 8);
        uint32_t flags = FM_readLe32(entry + 16);
        const uint8_t *memory;
        uint32_t byte;
        if (bitmap[run / 8u] & (1u << (run % 8u)))
            continue;
        if (flags & ~(FM_BOOT_PATCH_RUN_EXECUTABLE | FM_BOOT_PATCH_RUN_OLD_CRC32 |
                      FM_BOOT_PATCH_RUN_UNCHECKED | FM_BOOT_PATCH_RUN_CALL))
            fail(resident, group, FM_BOOT_PATCH_FAILURE_ARGUMENT, entry, 0, access);
        if (flags & FM_BOOT_PATCH_RUN_CALL) {
            if (length != 0u)
                fail(resident, group, FM_BOOT_PATCH_FAILURE_ARGUMENT, entry, 0, access);
            continue;
        }
        if (!eligible(address, length, range_base, range_length)) {
            remaining++;
            continue;
        }
        memory = (const uint8_t *)fm_boot_patch_memory(address + access, length);
        if (!memory && length != 0u)
            fail(resident, group, FM_BOOT_PATCH_FAILURE_MEMORY, entry, 0, access);
        if (flags & FM_BOOT_PATCH_RUN_UNCHECKED)
            continue;
        if (flags & FM_BOOT_PATCH_RUN_OLD_CRC32) {
            uint32_t expected = FM_readLe32(blob + old_offset);
            uint32_t found = fm_boot_patch_crc32(memory, length);
            if (found != expected) {
                record->run_address = address;
                record->length = length;
                record->trigger_site = FM_readLe32(group_entry + 8);
                record->offset = 0;
                record->expected = expected;
                record->found = found;
                fail(resident, group, FM_BOOT_PATCH_FAILURE_DIGEST, 0, 0, 0);
            }
            continue;
        }
        byte = first_difference(memory, blob + old_offset, length);
        if (byte != length)
            fail(resident, group, FM_BOOT_PATCH_FAILURE_CHECK, entry, byte, access);
    }

    for (index = 0; index < group_runs; index++) {
        uint32_t run = first_run + index;
        const uint8_t *entry = base + resident->run_offset + run * RUN_ENTRY_SIZE;
        uint32_t address = FM_readLe32(entry);
        uint32_t length = FM_readLe32(entry + 4);
        uint32_t new_offset = FM_readLe32(entry + 12);
        uint32_t flags = FM_readLe32(entry + 16);
        uint8_t *memory;
        if ((bitmap[run / 8u] & (1u << (run % 8u))) ||
            (flags & FM_BOOT_PATCH_RUN_CALL) ||
            !eligible(address, length, range_base, range_length))
            continue;
        memory = (uint8_t *)fm_boot_patch_memory(address + access, length);
        copy_run(memory, blob + new_offset, length);
        if ((flags & FM_BOOT_PATCH_RUN_EXECUTABLE) && length != 0u && access == 0u)
            fm_boot_patch_cache_maintain(address, length);
        bitmap[run / 8u] |= (uint8_t)(1u << (run % 8u));
    }

    if (remaining == 0u) {
        resident->state = group + 1u;
        record->state = resident->state;
        if (group < FM_BOOT_PATCH_OUTCOME_GROUPS)
            record->group_state[group] = FM_BOOT_PATCH_GROUP_APPLIED;
        /* Calls run once the whole group is live, in table order. */
        for (index = 0; index < group_runs; index++) {
            uint32_t run = first_run + index;
            const uint8_t *entry = base + resident->run_offset + run * RUN_ENTRY_SIZE;
            if (!(FM_readLe32(entry + 16) & FM_BOOT_PATCH_RUN_CALL) ||
                (bitmap[run / 8u] & (1u << (run % 8u))))
                continue;
            bitmap[run / 8u] |= (uint8_t)(1u << (run % 8u));
            ((void (*)(void))(uintptr_t)FM_readLe32(entry))();
        }
        fm_boot_patch_group_mark(group, 1u);
        /* A group with trigger site 0 has no trigger of its own: it applies
         * now, in the call that completed the group before it. The builder
         * ends every patch with one, which puts the stock instruction back at
         * each trigger that can fire again, so nothing calls this code once
         * the boot is fully patched and stock may reuse its memory. */
        if (resident->state < resident->group_count &&
            FM_readLe32(base + resident->group_offset +
                   resident->state * GROUP_ENTRY_SIZE + 8u) == 0u)
            return fm_boot_patch_apply_group_at(resident, resident->state, 0u,
                                                0xffffffffu, 0u);
    } else {
        fm_boot_patch_group_mark(group, 1u);
    }
    return FM_BOOT_PATCH_OK;
}

int32_t fm_boot_patch_apply_group(uint32_t group, uint32_t base, uint32_t length,
                                  uint32_t access)
{
    return fm_boot_patch_apply_group_at(&fm_boot_patch_resident, group, base, length,
                                        access);
}
