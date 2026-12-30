#ifndef XP5_CARD_BOOT_H
#define XP5_CARD_BOOT_H
#include <stdint.h>

struct setup_sd_phy_payload {
    uint64_t offset, bytes, destination[2];
};
struct setup_sd_card_boot {
    uint64_t abi, enabled, layout_marker, jedec_id, dma_copy;
    uint64_t file_size, namespace_offset, namespace_bytes;
    uint64_t secondary_sgi[3];
    struct setup_sd_phy_payload phy[4];
};
extern volatile struct setup_sd_card_boot setup_sd_card_boot;
uint32_t setup_sd_layout_marker(uintptr_t ignored);
void setup_sd_flash_info(const uint32_t *ignored, uint32_t *output);
int setup_sd_phy_imem(uint32_t phy);
int setup_sd_phy_dmem(uint32_t phy);
struct setup_sd_runtime {
    uint64_t abi, lock, unlock, lock_id, state;
};
extern volatile struct setup_sd_runtime setup_sd_runtime;
struct setup_sd_read_request {
    uint64_t destination, source;
    uint32_t bytes, mode, coherent;
};
int setup_sd_firmware_read(const struct setup_sd_read_request *request);
int setup_sd_training_backup(void);
int setup_sd_firmware_initialize(void);
#endif
