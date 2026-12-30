/* X-E5 1.12: the big buffers of pixel shift beside the mod image
 * (../include/fm_pixel_shift_memory.h, FM_PixelShiftMemory_part).
 *
 * The SD boot v2 loader stages FFDB/XE5MOD.BIN at the target's
 * sd_boot_staged_bundle (4 MiB) before the firmware starts; the resident
 * loader installs the bundle from that copy, and nothing reads the copy
 * after that (tools/sd_boot/xe5_card_loader/README.md: the firmware does
 * not know that memory). Its top 256 KiB stay free for the big buffers of
 * the X-E5's Wi-Fi agent, which is not in the tree yet (lib/debug-agent/xe5,
 * pull request 5073) and puts the files it is sent below them. The parts here lie right below the agent's buffers, in
 * the order of the enum, at the target's sd_boot_staged_pixel_shift; the
 * agent's uploads end there.
 *
 * Nothing here runs before the bundle is installed: a part is taken by its
 * own library at its first use. Every page of a part must be mapped for
 * writing at its own address (the DSP is given these addresses) and be the
 * same kind of memory as the mod image, cached the same way
 * (lib/memory-map), so the buffers are what they were inside the image; otherwise the part is not handed out
 * and its library does without it. A part is zeroed when first taken. */
#include <stdint.h>
#include "../include/fm_pixel_shift_memory.h"
#include "fm_memory_map.h"
#include "pixel_shift_memory_xp5_target.generated.h"

enum {
    PAGE = 0x1000,
    AGENT_BYTES = 0x40000, /* the staging's top, for the Wi-Fi agent of pull request 5073 */
};

#define STAGING_END ((uint64_t)PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_BUNDLE + PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_BUNDLE_BYTES)
#define PARTS_FIRST ((uint64_t)PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_PIXEL_SHIFT)
#define PARTS_BYTES ((uint64_t)FM_PIXEL_SHIFT_MEMORY_DSP_BYTES + FM_PIXEL_SHIFT_MEMORY_CALIBRATION_BYTES + \
                     FM_PIXEL_SHIFT_MEMORY_WORKERS_BYTES)

_Static_assert(PARTS_BYTES == PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_PIXEL_SHIFT_BYTES, "the target's place holds the parts");
_Static_assert(PARTS_FIRST >= (uint64_t)PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_BUNDLE &&
               PARTS_FIRST + PARTS_BYTES + AGENT_BYTES == STAGING_END, "right below the agent's buffers, in the staging");
_Static_assert(PARTS_FIRST % PAGE == 0 && FM_PIXEL_SHIFT_MEMORY_DSP_BYTES % PAGE == 0 &&
               FM_PIXEL_SHIFT_MEMORY_CALIBRATION_BYTES % PAGE == 0 && FM_PIXEL_SHIFT_MEMORY_WORKERS_BYTES % PAGE == 0,
               "whole pages");

static const uint32_t part_bytes[FM_PIXEL_SHIFT_MEMORY_PARTS] = {
    FM_PIXEL_SHIFT_MEMORY_DSP_BYTES, FM_PIXEL_SHIFT_MEMORY_CALIBRATION_BYTES, FM_PIXEL_SHIFT_MEMORY_WORKERS_BYTES,
};
/* 0 not looked at, 1 handed out, 2 refused. */
static uint8_t part_state[FM_PIXEL_SHIFT_MEMORY_PARTS];
/* In the mod image: a part must be mapped as this is. */
static uint32_t image_page;

static uint64_t part_first(uint32_t part)
{
    uint64_t first = PARTS_FIRST;
    uint32_t i;
    for (i = 0; i < part; ++i) first += part_bytes[i];
    return first;
}

static uint32_t part_usable(uint64_t first, uint32_t bytes)
{
    struct FM_MemoryMapRun image, part;
    return FM_MemoryMap_describe(&image_page, sizeof image_page, &image) && image.writable &&
           FM_MemoryMap_describe((const void *)(uintptr_t)first, bytes, &part) && part.bytes == bytes && part.writable &&
           part.physical == first && part.normal == image.normal && part.inner_cached == image.inner_cached &&
           part.outer_cached == image.outer_cached;
}

void *FM_PixelShiftMemory_part(uint32_t part)
{
    uint64_t first, *word, *end;
    if (part >= (uint32_t)FM_PIXEL_SHIFT_MEMORY_PARTS) return 0;
    first = part_first(part);
    if (part_state[part] == 1u) return (void *)(uintptr_t)first;
    if (part_state[part] == 2u || !part_usable(first, part_bytes[part])) {
        part_state[part] = 2u;
        return 0;
    }
    end = (uint64_t *)(uintptr_t)(first + part_bytes[part]);
    for (word = (uint64_t *)(uintptr_t)first; word < end; ++word) *(volatile uint64_t *)word = 0;
    part_state[part] = 1u;
    return (void *)(uintptr_t)first;
}

uint32_t FM_PixelShiftMemory_partState(uint32_t part)
{
    return part < (uint32_t)FM_PIXEL_SHIFT_MEMORY_PARTS ? part_state[part] : 2u;
}

uint64_t FM_PixelShiftMemory_partSum(uint32_t part)
{
    const uint64_t *word, *end;
    uint64_t first, sum = 0;
    if (part >= (uint32_t)FM_PIXEL_SHIFT_MEMORY_PARTS) return 0;
    first = part_first(part);
    if (!part_usable(first, part_bytes[part])) return 0;
    end = (const uint64_t *)(uintptr_t)(first + part_bytes[part]);
    for (word = (const uint64_t *)(uintptr_t)first; word < end; ++word) sum = (sum << 1 | sum >> 63) ^ *(const volatile uint64_t *)word;
    return sum;
}
