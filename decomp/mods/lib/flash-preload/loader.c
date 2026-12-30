/* Load linked mod regions before the stock loader releases application code. */
#include "x70mod.h"
typedef unsigned int u32;
typedef unsigned char u8;
struct flash_preload_region { u32 flash, address, bytes; };
struct flash_preload_config {
    u32 count, block_bytes, scratch;
    struct flash_preload_region regions[3];
};
extern const struct flash_preload_config flash_preload_config;
extern int flash_preload_stock_section4(void);
extern int flash_preload_stock_read(u32 offset, u32 destination, u32 blocks, u32 flags);
extern const u32 flash_preload_call;

int flash_preload(void)
{
    const struct flash_preload_config *config = &flash_preload_config;
    int status = flash_preload_stock_section4();
    u32 index;
    if (status) return status;
    for (index = 0; index < config->count; ++index) {
        const struct flash_preload_region *region = &config->regions[index];
        u32 offset = 0;
        while (offset < region->bytes) {
            u32 remaining = region->bytes - offset;
            u32 destination = remaining >= config->block_bytes ? region->address + offset : config->scratch;
            status = flash_preload_stock_read(region->flash + offset, destination, 1, 1);
            if (status) return status;
            if (remaining < config->block_bytes) {
                volatile u8 *out = (volatile u8 *)(region->address + offset);
                const volatile u8 *in = (const volatile u8 *)config->scratch;
                while (remaining--) *out++ = *in++;
                break;
            }
            offset += config->block_bytes;
        }
    }
    __asm__ volatile("dsb sy\n\tisb" : : : "memory");
    return 0;
}
FM_HOOK_BL(&flash_preload_call, flash_preload);
