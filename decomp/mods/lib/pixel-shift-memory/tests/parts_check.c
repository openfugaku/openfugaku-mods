/* The big buffers beside the mod image: a part is handed out, zeroed once,
 * only where memory-map says all of it is writable, at its own address and
 * mapped like the mod image. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "fm_memory_map.h"
#include "fm_pixel_shift_memory.h"
#include "pixel_shift_memory_xp5_target.generated.h"

#define FIRST ((uintptr_t)PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_PIXEL_SHIFT)
#define BYTES ((size_t)PIXEL_SHIFT_MEMORY_XP5_SD_BOOT_STAGED_PIXEL_SHIFT_BYTES)

static const struct FM_MemoryMapRun like_image = {.mapped = 1, .normal = 1, .inner_cached = 1, .outer_cached = 1, .readable = 1, .writable = 1};
static struct FM_MemoryMapRun staging;
static unsigned int covered;
static uint64_t moved;

int FM_MemoryMap_describe(const void *start, unsigned int bytes, struct FM_MemoryMapRun *out)
{
    const uintptr_t at = (uintptr_t)start;
    const int part = at >= FIRST && at < FIRST + BYTES;
    *out = part ? staging : like_image;
    out->physical = at + (part ? moved : 0x40000000u);
    out->bytes = part && covered && covered < bytes ? covered : bytes;
    return 1;
}

int main(void)
{
    struct FM_MemoryMapRun other[4] = {like_image, like_image, like_image, like_image};
    uint8_t *dsp, *workers;
    assert(mmap((void *)FIRST, BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == (void *)FIRST);
    memset((void *)FIRST, 0xa5, BYTES);

    other[0].writable = other[1].inner_cached = other[2].outer_cached = other[3].normal = 0;
    for (int i = 0; i < 4; ++i) {
        staging = other[i];
        assert(!FM_PixelShiftMemory_partSum(FM_PIXEL_SHIFT_MEMORY_CALIBRATION));
    }
    staging = like_image;
    moved = 0x1000;
    assert(!FM_PixelShiftMemory_partSum(FM_PIXEL_SHIFT_MEMORY_CALIBRATION));
    moved = 0;
    covered = FM_PIXEL_SHIFT_MEMORY_CALIBRATION_BYTES - 0x1000u; /* its last page is not */
    assert(!FM_PixelShiftMemory_part(FM_PIXEL_SHIFT_MEMORY_CALIBRATION));
    covered = 0;
    assert(!FM_PixelShiftMemory_part(FM_PIXEL_SHIFT_MEMORY_CALIBRATION)); /* a refusal stays */
    assert(FM_PixelShiftMemory_partState(FM_PIXEL_SHIFT_MEMORY_CALIBRATION) == 2);

    dsp = FM_PixelShiftMemory_part(FM_PIXEL_SHIFT_MEMORY_DSP);
    workers = FM_PixelShiftMemory_part(FM_PIXEL_SHIFT_MEMORY_WORKERS);
    assert((uintptr_t)dsp == FIRST && workers == dsp + FM_PIXEL_SHIFT_MEMORY_DSP_BYTES + FM_PIXEL_SHIFT_MEMORY_CALIBRATION_BYTES);
    assert(!FM_PixelShiftMemory_partSum(FM_PIXEL_SHIFT_MEMORY_DSP) && !workers[0] && !workers[FM_PIXEL_SHIFT_MEMORY_WORKERS_BYTES - 1]);
    assert(dsp[FM_PIXEL_SHIFT_MEMORY_DSP_BYTES] == 0xa5 && workers[-1] == 0xa5); /* the refused one is not touched */
    dsp[8] = 1;
    assert(FM_PixelShiftMemory_part(FM_PIXEL_SHIFT_MEMORY_DSP) == dsp && dsp[8] == 1); /* zeroed the first time only */
    assert(FM_PixelShiftMemory_partSum(FM_PIXEL_SHIFT_MEMORY_DSP) != 0);
    assert(!FM_PixelShiftMemory_part(FM_PIXEL_SHIFT_MEMORY_PARTS));
    puts("pixel-shift-memory parts: OK");
    return 0;
}
