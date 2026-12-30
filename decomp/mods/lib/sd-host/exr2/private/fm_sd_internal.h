/* EXR II SD0 register contract shared by the driver sources. */
#ifndef FM_SD_INTERNAL_H
#define FM_SD_INTERNAL_H

#include <stdint.h>
#include "../include/fm_sd_controller.h"
#include "fm_sd_protocol.h"

#define FM_SD_DMA_ADDRESS 0x00u
#define FM_SD_BLOCK_SIZE 0x04u
#define FM_SD_BLOCK_COUNT 0x06u
#define FM_SD_ARGUMENT 0x08u
#define FM_SD_TRANSFER_COMMAND 0x0cu
#define FM_SD_DATA_PORT 0x20u
#define FM_SD_HOST_CONTROL 0x28u
#define FM_SD_NORMAL_STATUS_ENABLE 0x34u
#define FM_SD_ERROR_STATUS_ENABLE 0x36u
#define FM_SD_NORMAL_SIGNAL_ENABLE 0x38u
#define FM_SD_ERROR_SIGNAL_ENABLE 0x3au
#define FM_SD_HOST_CONTROL_2 0x3eu

#define FM_SD_SECTOR_BYTES 512u
#define FM_SD_BLOCK_SIZE_WORD 0x00000200u

#define FM_SD_RESET_ALL 0x00000100u
#define FM_SD_RESET_COMMAND 0x00000200u
#define FM_SD_RESET_DATA 0x00000400u
#define FM_SD_RESET_MASK 0x00000700u
#define FM_SD_TIMEOUT_VALUE 0x0000000eu
#define FM_SD_HOST_POWER_VOLTAGE 0x00000f00u
#define FM_SD_HOST_HIGH_SPEED 0x00000004u
#define FM_SD_HOST_FOUR_BIT 0x00000002u
#define FM_SD_HOST_DMA_MASK 0x00000018u

#define FM_SD_CLOCK_ENABLE 0x00000001u
#define FM_SD_CLOCK_READY 0x00000007u

#define FM_SD_STATUS_COMMAND_COMPLETE 0x0001u
#define FM_SD_STATUS_TRANSFER_COMPLETE 0x0002u
#define FM_SD_STATUS_DMA_BOUNDARY 0x0008u
#define FM_SD_STATUS_BUFFER_READ_READY 0x0020u
#define FM_SD_STATUS_ERROR 0x8000u
#define FM_SD_ERROR_COMMAND_TIMEOUT 0x0001u
#define FM_SD_ERROR_DATA_CRC 0x0020u
#define FM_SD_PRESENT_INSERTED (1u << 16)

#define FM_SD_CMD6_SWITCH 0x063a0011u
/* CMD7 without a response: RCA 0 deselects, and no card answers. */
#define FM_SD_CMD7_DESELECT 0x07000000u
#define FM_SD_CMD12 0x0cdb0000u
#define FM_SD_CMD17_PIO 0x113a0010u
#define FM_SD_CMD18_SDMA 0x123a0037u
#define FM_SD_CMD25_SDMA 0x193a0027u

/* R1 error bits used by the ROM's CMD17 and by stock initialization. */

static inline volatile uint16_t *FM_SDHost_reg16(const struct FM_SDHost *sd,
                                              uint32_t offset)
{
    return (volatile uint16_t *)(sd->base + offset);
}

static inline volatile uint32_t *FM_SDHost_reg32(const struct FM_SDHost *sd,
                                              uint32_t offset)
{
    return (volatile uint32_t *)(sd->base + offset);
}

static inline uint16_t FM_SDHost_read16(const struct FM_SDHost *sd, uint32_t offset)
{
    return *FM_SDHost_reg16(sd, offset);
}

static inline uint32_t FM_SDHost_read32(const struct FM_SDHost *sd, uint32_t offset)
{
    return *FM_SDHost_reg32(sd, offset);
}

static inline void FM_SDHost_write16(const struct FM_SDHost *sd, uint32_t offset,
                                  uint16_t value)
{
    *FM_SDHost_reg16(sd, offset) = value;
}

static inline void FM_SDHost_write32(const struct FM_SDHost *sd, uint32_t offset,
                                  uint32_t value)
{
    *FM_SDHost_reg32(sd, offset) = value;
}

static inline void FM_SDHost_barrier(void)
{
    __asm__ __volatile__("dsb" ::: "memory");
}

static inline void FM_SDHost_progress(struct FM_SDHost *sd, enum FM_SDHost_progress_point point,
                                   uint16_t normal, uint32_t value)
{
    if (sd->progress != 0)
        sd->progress(sd->progress_context, point, sd->last_command, normal, value);
}

void FM_SDHost_clear_status(struct FM_SDHost *sd);

void FM_SDHost_delay(struct FM_SDHost *sd, uint32_t units);

/* Back from the fast clock to transfer_clock; a no-op when not fast. */
int FM_SDHost_slow_clock(struct FM_SDHost *sd);
/* CMD13: the selected card answers and is in Transfer state. */
int FM_SDHost_check_transfer_state(struct FM_SDHost *sd);
/* Query/set group 1 function 1 through a 64-byte CMD6 SDMA status. */
int FM_SDHost_switch_function(struct FM_SDHost *sd, uint32_t argument);
int FM_SDHost_host_setup(struct FM_SDHost *sd);

/* Run one command and wait for required normal-status bits. response may be
 * null; response_words selects 1..8 halfwords. normal and error are optional
 * final status snapshots. */
int FM_SDHost_command(struct FM_SDHost *sd, uint32_t request, uint32_t argument,
                   uint16_t *response, uint32_t response_words,
                   uint16_t required, uint16_t *normal, uint16_t *error);

#endif
