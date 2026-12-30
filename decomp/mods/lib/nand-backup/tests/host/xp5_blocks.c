/* Host test for XP5 NOR flash block lease/reader and aarch64 power-hold. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

#define NAND_BACKUP_NOR_FLASH_WINDOW 0xf0000000u
#define NAND_BACKUP_NOR_FLASH_SIZE 0x8000000u

static int flash_read_calls;
static void *last_dst;
static uint64_t last_src;
static uint32_t last_size, last_wait;
static int flash_read_status;

int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait)
{
    ++flash_read_calls;
    last_dst = destination;
    last_src = source;
    last_size = size;
    last_wait = wait;
    return flash_read_status;
}

static int malloc_count, free_count, refuse_malloc;
void *x70_malloc(unsigned int size)
{
    if (refuse_malloc)
        return 0;
    ++malloc_count;
    return malloc(size);
}
void x70_free(void *ptr)
{
    if (ptr) {
        ++free_count;
        free(ptr);
    }
}

#include "../../xp5/blocks.c"

int main(void)
{
    unsigned char *data;

    int raw_fallback = 1;

    assert(FM_NandBlocks_flashSize() == (uint64_t)NAND_BACKUP_NOR_FLASH_SIZE);
    assert(FM_NandBlocks_driverUp() == 1);
    FM_NandBlocks_driverDown();

    refuse_malloc = 1;
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == FM_NAND_MEMORY);
    refuse_malloc = 0;

    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == 1);
    data = FM_NandBlocks_data(FM_NAND_JOB_BACKUP);
    assert(data != 0 && ((uintptr_t)data & 63u) == 0);
    assert(FM_NandBlocks_acquire(FM_NAND_JOB_BLOCKS) == FM_NAND_BUSY);

    assert(FM_NandBlocks_readRange(3ULL * FM_NAND_BLOCK_BYTES, FM_NAND_BLOCK_BYTES, data,
                                   &raw_fallback) == 0);
    assert(raw_fallback == 0);
    assert(flash_read_calls == 1 && last_dst == data &&
           last_src == 0xf0000000ULL + 3ULL * FM_NAND_BLOCK_BYTES &&
           last_size == FM_NAND_BLOCK_BYTES && last_wait == 0);
    assert(FM_NandBlocks_readRange(NAND_BACKUP_NOR_FLASH_SIZE, FM_NAND_BLOCK_BYTES, data,
                                   &raw_fallback) == -1);
    assert(FM_NandBlocks_readRange(0, 0, data, &raw_fallback) == -1);
    assert(flash_read_calls == 1);

    assert(FM_NandBlocks_quarantine(FM_NAND_JOB_BACKUP) == 1);
    assert(FM_NandBlocks_quarantined() == 1);
    assert(FM_NandBlocks_data(FM_NAND_JOB_BACKUP) == 0);
    FM_NandBlocks_release(FM_NAND_JOB_QUARANTINE);
    assert(FM_NandBlocks_quarantined() == 0);
    assert(malloc_count == 1 && free_count == 1);

    return 0;
}
