#include "fm_boot_caches.h"

#define SCTLR_MPU 0x1u
#define SCTLR_DATA_CACHE 0x4u
#define SCTLR_INSTRUCTION_CACHE 0x1000u

/* The stock loader's map with C=1,B=0 (write-through, no write-allocate) in
 * place of its write-back 0x303. Access words: AP full access in bits 10:8,
 * TEX 5:3, S 2, C 1, B 0. Size words carry the region size in bits 5:1; the
 * enable bit is added when written. */
static const struct {
    uint32_t base, access, size;
} regions[5] = {
    {0x00000000u, 0x302u, 0x3au}, /* DRAM, 1 GiB, cached */
    {0x40000000u, 0x30cu, 0x3au}, /* uncached DRAM alias, 1 GiB */
    {0x80000000u, 0x305u, 0x3cu}, /* devices, 2 GiB */
    {0xfff00000u, 0x30cu, 0x16u}, /* 4 KiB, normal uncached */
    {0xffff0000u, 0x302u, 0x1eu}, /* boot ROM and TCM, 64 KiB */
};

static uint32_t read_control(void)
{
    uint32_t value;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(value));
    return value;
}

static void write_control(uint32_t value)
{
    __asm__ volatile("dsb\n\tmcr p15, 0, %0, c1, c0, 0\n\tisb" :: "r"(value) : "memory");
}

static void select_region(uint32_t index)
{
    __asm__ volatile("mcr p15, 0, %0, c6, c2, 0\n\tisb" :: "r"(index) : "memory");
}

static void write_region(uint32_t base, uint32_t size, uint32_t access)
{
    __asm__ volatile("mcr p15, 0, %0, c6, c1, 0\n\t"
                     "mcr p15, 0, %1, c6, c1, 4\n\t"
                     "mcr p15, 0, %2, c6, c1, 2"
                     :: "r"(base), "r"(access), "r"(size) : "memory");
}

/* As the stock loader does before enabling (0x1a68): the Cortex-R4
 * invalidate-entire-data-cache operation, then ICIALLU. */
static void invalidate_caches(void)
{
    uint32_t zero = 0;
    __asm__ volatile("dsb\n\t"
                     "mcr p15, 0, %0, c15, c5, 0\n\t"
                     "mcr p15, 0, %0, c7, c5, 0\n\t"
                     "dsb\n\tisb" :: "r"(zero) : "memory");
}

static uint32_t region_count(void)
{
    uint32_t type;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 4" : "=r"(type));
    type = (type >> 8) & 0xffu;
    return type > FM_BOOT_CACHES_MAX_REGIONS ? FM_BOOT_CACHES_MAX_REGIONS : type;
}

void fm_boot_caches_enable(struct fm_boot_caches *saved)
{
    uint32_t index;
    saved->control = read_control();
    __asm__ volatile("mrc p15, 0, %0, c6, c2, 0" : "=r"(saved->region_number));
    saved->regions = region_count();
    for (index = 0; index < saved->regions; ++index) {
        select_region(index);
        __asm__ volatile("mrc p15, 0, %0, c6, c1, 0\n\t"
                         "mrc p15, 0, %1, c6, c1, 2\n\t"
                         "mrc p15, 0, %2, c6, c1, 4"
                         : "=r"(saved->base[index]), "=r"(saved->size[index]),
                           "=r"(saved->access[index]));
    }
    saved->enabled = 0;
    if (saved->control & SCTLR_DATA_CACHE)
        return;
    write_control(saved->control & ~(SCTLR_MPU | SCTLR_INSTRUCTION_CACHE));
    invalidate_caches();
    for (index = 0; index < saved->regions; ++index) {
        select_region(index);
        if (index < sizeof regions / sizeof regions[0])
            write_region(regions[index].base, regions[index].size | 1u, regions[index].access);
        else
            write_region(0, 0, 0);
    }
    write_control(saved->control | SCTLR_MPU | SCTLR_DATA_CACHE | SCTLR_INSTRUCTION_CACHE);
    saved->enabled = 1;
}

void fm_boot_caches_restore(struct fm_boot_caches *saved)
{
    uint32_t index;
    if (!saved->enabled)
        return;
    saved->enabled = 0;
    write_control(saved->control &
                  ~(SCTLR_MPU | SCTLR_DATA_CACHE | SCTLR_INSTRUCTION_CACHE));
    invalidate_caches();
    for (index = 0; index < saved->regions; ++index) {
        select_region(index);
        write_region(saved->base[index], saved->size[index], saved->access[index]);
    }
    select_region(saved->region_number);
    write_control(saved->control);
}
