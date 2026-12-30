#include "../include/fm_boot_patch.h"
#include "fm_boot_patch_format.h"
#include "fm_boot_patch_cache.h"
#include "fm_word_access.h"
#include "private/memory.h"

/* Stage 3 has one reader and zeroed BSS. The resident program never links
 * this workspace or uses its stack for the 4 KiB slice-by-four table. */
static FM_PatchCrcTable table;

void fm_boot_patch_crc_start(struct fm_boot_patch_crc *crc)
{
    FM_BootFormat_start(&table, crc);
}

void fm_boot_patch_crc_feed(struct fm_boot_patch_crc *crc, const void *data, uint32_t length)
{
    FM_BootFormat_feed(&table, crc, data, length);
}

uint32_t fm_boot_patch_crc_bytes(const void *data, uint32_t length)
{
    return FM_BootFormat_bytes(&table, data, length);
}

int32_t fm_boot_patch_parse(const void *file, uint32_t size, const char *firmware_id,
                            const struct fm_boot_patch_crc *crc, struct fm_boot_patch *patch)
{
    return FM_BootFormat_parse(&table, file, size, firmware_id, crc, patch);
}

int32_t fm_boot_patch_verify(struct fm_boot_patch *patch)
{
    return FM_BootFormat_verify(patch, fm_boot_patch_memory);
}

/* The resident part can move down over its own staged file. Keep forward
 * byte semantics for overlapping destinations above the source. */
static void copy_forward(uint8_t *to, const uint8_t *from, uint32_t length)
{
    if (!(((uintptr_t)to | (uintptr_t)from) & 3u) &&
        ((uintptr_t)to <= (uintptr_t)from || (uintptr_t)to - (uintptr_t)from >= length)) {
        while (length >= 16u) {
            const FM_PatchWord *source = (const FM_PatchWord *)from;
            FM_PatchWord *target = (FM_PatchWord *)to;
            uint32_t a = source[0], b = source[1], c = source[2], d = source[3];
            target[0] = a; target[1] = b; target[2] = c; target[3] = d;
            to += 16; from += 16; length -= 16u;
        }
    }
    while (length--)
        *to++ = *from++;
}

static void zero_forward(uint8_t *to, uint32_t length)
{
    while (length && ((uintptr_t)to & 3u)) {
        *to++ = 0;
        length--;
    }
    while (length >= 16u) {
        FM_PatchWord *target = (FM_PatchWord *)to;
        target[0] = 0;
        target[1] = 0;
        target[2] = 0;
        target[3] = 0;
        to += 16u;
        length -= 16u;
    }
    while (length--)
        *to++ = 0;
}

int32_t fm_boot_patch_copy_resident(const struct fm_boot_patch *patch)
{
    uint8_t *memory;
    const uint8_t *stored;
    uint32_t head;
    int32_t result;
    if (!patch || !patch->file)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    memory = (uint8_t *)fm_boot_patch_memory(patch->resident_address,
                                             patch->resident_size);
    if (!memory)
        return FM_BOOT_PATCH_ERROR_MEMORY;
    stored = patch->file + patch->resident_offset;
    head = patch->resident_head_size;
    if (head == patch->resident_size) {
        copy_forward(memory, stored, patch->resident_size);
    } else {
        /* The head copy may land on the stored bytes only at or below them,
         * and the blob decodes over what the head copy has already read. */
        if (((uintptr_t)stored & 3u) ||
            ((uintptr_t)memory > (uintptr_t)stored &&
             (uintptr_t)memory - (uintptr_t)stored < patch->resident_stored_size))
            return FM_BOOT_PATCH_ERROR_RESIDENT;
        copy_forward(memory, stored, head);
        result = FM_BootFormat_unpack((FM_PatchWord *)(memory + head),
                              (patch->resident_size - head) / 4u,
                              (const FM_PatchWord *)(stored + head),
                              patch->resident_literal_size / 4u,
                              stored + head + patch->resident_literal_size,
                              patch->resident_stored_size - head -
                                  patch->resident_literal_size);
        if (result != FM_BOOT_PATCH_OK)
            return result;
    }
    fm_boot_patch_cache_maintain(patch->resident_address, patch->resident_size);
    return FM_BOOT_PATCH_OK;
}

int32_t fm_boot_patch_apply_immediate(const struct fm_boot_patch *patch)
{
    const uint8_t *blob;
    uint32_t index;
    if (!patch || !patch->file)
        return FM_BOOT_PATCH_ERROR_ARGUMENT;
    blob = patch->file + patch->blob_offset;
    for (index = 0; index < patch->immediate_count; index++) {
        const uint8_t *entry = patch->file + patch->immediate_offset +
                               index * FM_FORMAT_RUN_ENTRY_SIZE;
        uint32_t address = FM_readLe32(entry);
        uint32_t length = FM_readLe32(entry + 4);
        uint32_t new_offset = FM_readLe32(entry + 12);
        uint32_t flags = FM_readLe32(entry + 16);
        uint8_t *memory = (uint8_t *)fm_boot_patch_memory(address, length);
        if (!memory && length != 0u)
            return FM_BOOT_PATCH_ERROR_MEMORY;
        if (flags & FM_BOOT_PATCH_RUN_ZERO)
            zero_forward(memory, length);
        else
            copy_forward(memory, blob + new_offset, length);
        if ((flags & 1u) && length != 0u)
            fm_boot_patch_cache_maintain(address, length);
    }
    return FM_BOOT_PATCH_OK;
}

int32_t fm_boot_patch_install(struct fm_boot_patch *patch)
{
    int32_t result = fm_boot_patch_verify(patch);
    if (result != FM_BOOT_PATCH_OK)
        return result;
    result = fm_boot_patch_copy_resident(patch);
    if (result != FM_BOOT_PATCH_OK)
        return result;
    return fm_boot_patch_apply_immediate(patch);
}
