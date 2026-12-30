/* Polled single-block PIO reads and SDMA block transfers. */
#include <string.h>
#include "fm_caches.h"
#include "private/fm_sd_internal.h"

/* SDMA stops at every boundary of this size (block size bits 14:12 = 7,
 * 512 KiB) and needs the DMA interrupt to continue. Commands end at the
 * boundary instead, so a polled transfer never crosses one. */
#define FM_SD_DMA_BOUNDARY_BITS 0x7000u

static int FM_SDHost_status_error(struct FM_SDHost *sd, uint16_t error)
{
    if ((error & FM_SD_ERROR_DATA_CRC) != 0)
        return FM_SD_DATA_ERROR;
    if ((error & FM_SD_ERROR_COMMAND_TIMEOUT) != 0)
        return FM_SDHost_card_present(sd) ? FM_SD_TIMEOUT : FM_SD_NO_CARD;
    return FM_SD_COMMAND_ERROR;
}

static void FM_SDHost_stop_transfer(struct FM_SDHost *sd)
{
    uint16_t response[2];
    uint32_t attempt;

    if ((FM_SDHost_read32(sd, FM_SD_PRESENT_STATE) & 3u) != 0) {
        /* A timed-out data request can still own the data lines. Reset the
         * command and data state machines, restore the timeout nibble and
         * then try CMD12; the card selection and bus width are unchanged. */
        FM_SDHost_write16(sd, FM_SD_TIMEOUT_RESET,
                       FM_SD_RESET_COMMAND | FM_SD_RESET_DATA);
        for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
            if ((FM_SDHost_read16(sd, FM_SD_TIMEOUT_RESET) &
                 FM_SD_RESET_MASK) == 0)
                break;
            FM_SDHost_delay(sd, 1);
        }
        FM_SDHost_write16(sd, FM_SD_TIMEOUT_RESET, FM_SD_TIMEOUT_VALUE);
    }
    (void)FM_SDHost_command(sd, FM_SD_CMD12, 0, response, 2,
                         FM_SD_STATUS_COMMAND_COMPLETE, 0, 0);
    FM_SDHost_clear_status(sd);
}

static int FM_SDHost_wait_transfer(struct FM_SDHost *sd, uint16_t required)
{
    uint16_t normal;
    uint16_t error;
    uint32_t attempt;

    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        normal = FM_SDHost_read16(sd, FM_SD_NORMAL_STATUS);
        error = FM_SDHost_read16(sd, FM_SD_ERROR_STATUS);
        if (error != 0 || (normal & FM_SD_STATUS_ERROR) != 0)
            return FM_SDHost_status_error(sd, error);
        if ((normal & FM_SD_STATUS_DMA_BOUNDARY) != 0) {
            uint32_t address = FM_SDHost_read32(sd, FM_SD_DMA_ADDRESS);
            FM_SDHost_clear_status(sd);
            FM_SDHost_write32(sd, FM_SD_DMA_ADDRESS, address);
            FM_SDHost_barrier();
            continue;
        }
        if ((normal & required) == required)
            return FM_SD_OK;
        FM_SDHost_delay(sd, 1);
    }
    return FM_SD_TIMEOUT;
}

/* Issue one SDMA command; FM_SDHost_dma_finish waits for it. */
static void FM_SDHost_dma_start(struct FM_SDHost *sd, uint32_t lba,
                             uint32_t sectors, const void *buffer, int write)
{
    uint32_t argument = sd->high_capacity ? lba : (lba << 9);
    uint32_t request = write ? FM_SD_CMD25_SDMA : FM_SD_CMD18_SDMA;

    /* The host reads or writes memory directly. A write must find every
     * store in memory; a read must leave no line the CPU could still hit
     * instead of the new data. Buffers are whole sectors, so whole lines. */
    FM_Caches_transfer(buffer, sectors * FM_SD_SECTOR_BYTES, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_SDHost_clear_status(sd);
    FM_SDHost_write16(sd, FM_SD_BLOCK_SIZE,
                   (uint16_t)(FM_SD_BLOCK_SIZE_WORD | FM_SD_DMA_BOUNDARY_BITS));
    FM_SDHost_write16(sd, FM_SD_BLOCK_COUNT, (uint16_t)sectors);
    FM_SDHost_write32(sd, FM_SD_DMA_ADDRESS, (uint32_t)(uintptr_t)buffer);
    FM_SDHost_barrier();
    FM_SDHost_write32(sd, FM_SD_ARGUMENT, argument);
    FM_SDHost_write32(sd, FM_SD_TRANSFER_COMMAND, request);
    FM_SDHost_barrier();
}

static int FM_SDHost_dma_finish(struct FM_SDHost *sd, uint32_t sectors,
                             const void *buffer, int write)
{
    int result = FM_SDHost_wait_transfer(sd, FM_SD_STATUS_TRANSFER_COMPLETE);
    /* Lines the CPU fetched while the host wrote (a prefetch past the
     * previous part, say) are stale. */
    if (!write)
        FM_Caches_transfer(buffer, sectors * FM_SD_SECTOR_BYTES, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    if (result != FM_SD_OK) {
        FM_SDHost_stop_transfer(sd);
        return result;
    }
    FM_SDHost_clear_status(sd);
    return FM_SD_OK;
}

static int FM_SDHost_dma_transfer(struct FM_SDHost *sd, uint32_t lba,
                               uint32_t sectors, const void *buffer, int write)
{
    FM_SDHost_dma_start(sd, lba, sectors, buffer, write);
    return FM_SDHost_dma_finish(sd, sectors, buffer, write);
}

/* Stock sdhc_read_selected_status (0x9b13dc) uses a 64-byte SDMA
 * SWITCH_FUNC response, separate from the 512-byte sector transfer size. */
int FM_SDHost_switch_function(struct FM_SDHost *sd, uint32_t argument)
{
    uint16_t response[2];
    uint32_t r1;
    int result;

    FM_Caches_transfer(sd->bounce, 64, FM_CACHES_CLEAN_INVALIDATE, FM_CACHES_NONE);
    FM_SDHost_write16(sd, FM_SD_BLOCK_SIZE, 64);
    FM_SDHost_write16(sd, FM_SD_BLOCK_COUNT, 1);
    FM_SDHost_write32(sd, FM_SD_DMA_ADDRESS, (uint32_t)(uintptr_t)sd->bounce);
    FM_SDHost_barrier();
    result = FM_SDHost_command(sd, FM_SD_CMD6_SWITCH, argument, response, 2,
                            FM_SD_STATUS_TRANSFER_COMPLETE, 0, 0);
    FM_Caches_transfer(sd->bounce, 64, FM_CACHES_INVALIDATE, FM_CACHES_NONE);
    if (result != FM_SD_OK) {
        FM_SDHost_stop_transfer(sd);
    } else {
        r1 = (uint32_t)response[0] | ((uint32_t)response[1] << 16);
        if ((r1 & FM_SD_R1_ERROR_MASK) != 0)
            result = FM_SD_CARD_ERROR;
        /* Query checks capability; switch must confirm the requested function. */
        else if ((sd->bounce[13] & (1u << (argument & 15u))) == 0 ||
                 ((argument & 0x80000000u) != 0 &&
                  (sd->bounce[16] & 15u) != (argument & 15u)))
            result = FM_SD_UNSUPPORTED_CARD;
        FM_SDHost_clear_status(sd);
    }
    FM_SDHost_write16(sd, FM_SD_BLOCK_SIZE, FM_SD_BLOCK_SIZE_WORD);
    FM_SDHost_write16(sd, FM_SD_BLOCK_COUNT, 0);
    return result;
}

static int FM_SDHost_pio_read_sector(struct FM_SDHost *sd, uint32_t lba,
                                  void *buffer)
{
    uint8_t *bytes = buffer;
    uint32_t argument = sd->high_capacity ? lba : (lba << 9);
    uint32_t index;
    uint16_t normal = 0;
    uint16_t error = 0;
    uint16_t status_enable;
    uint32_t attempt;
    int result;

    status_enable = FM_SDHost_read16(sd, FM_SD_NORMAL_STATUS_ENABLE);
    FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS_ENABLE,
                   status_enable | FM_SD_STATUS_BUFFER_READ_READY);
    result = FM_SDHost_command(sd, FM_SD_CMD17_PIO, argument, 0, 0,
                            FM_SD_STATUS_BUFFER_READ_READY, &normal, &error);
    if (result != FM_SD_OK) {
        FM_SDHost_stop_transfer(sd);
        FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS_ENABLE, status_enable);
        return result;
    }

    for (index = 0; index < 128u; ++index) {
        uint32_t word = FM_SDHost_read32(sd, FM_SD_DATA_PORT);
        bytes[0] = (uint8_t)word;
        bytes[1] = (uint8_t)(word >> 8);
        bytes[2] = (uint8_t)(word >> 16);
        bytes[3] = (uint8_t)(word >> 24);
        bytes += 4;
    }

    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        normal = FM_SDHost_read16(sd, FM_SD_NORMAL_STATUS);
        error = FM_SDHost_read16(sd, FM_SD_ERROR_STATUS);
        if (error != 0 || (normal & FM_SD_STATUS_ERROR) != 0) {
            result = FM_SDHost_status_error(sd, error);
            FM_SDHost_stop_transfer(sd);
            FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS_ENABLE, status_enable);
            return result;
        }
        if ((normal & FM_SD_STATUS_TRANSFER_COMPLETE) != 0) {
            FM_SDHost_clear_status(sd);
            FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS_ENABLE, status_enable);
            return FM_SD_OK;
        }
        FM_SDHost_delay(sd, 1);
    }
    FM_SDHost_stop_transfer(sd);
    FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS_ENABLE, status_enable);
    return FM_SD_TIMEOUT;
}

/* A fast-clock transfer that fails drops to the slow clock and is retried
 * once (FM_SDHost_high_speed). */
static int FM_SDHost_dma_recover(struct FM_SDHost *sd, int result, uint32_t lba,
                              uint32_t sectors, const void *buffer, int write)
{
    if (!FM_SDProtocol_retrySlow(result, FM_SD_NO_CARD, sd->fast))
        return result;
    if (FM_SDHost_slow_clock(sd) != FM_SD_OK)
        return result;
    return FM_SDHost_dma_transfer(sd, lba, sectors, buffer, write);
}

static int FM_SDHost_dma_retry(struct FM_SDHost *sd, uint32_t lba, uint32_t sectors,
                            const void *buffer, int write)
{
    return FM_SDHost_dma_recover(sd, FM_SDHost_dma_transfer(sd, lba, sectors, buffer,
                                                      write),
                              lba, sectors, buffer, write);
}

static void FM_SDHost_received(struct FM_SDHost *sd, const void *data,
                            uint32_t sectors)
{
    if (sd->received != 0 && sectors != 0)
        sd->received(sd->received_context, data, sectors * FM_SD_SECTOR_BYTES);
}

static int FM_SDHost_pio_retry(struct FM_SDHost *sd, uint32_t lba, void *buffer)
{
    int result = FM_SDHost_pio_read_sector(sd, lba, buffer);
    if (!FM_SDProtocol_retrySlow(result, FM_SD_NO_CARD, sd->fast))
        return result;
    if (FM_SDHost_slow_clock(sd) != FM_SD_OK)
        return result;
    return FM_SDHost_pio_read_sector(sd, lba, buffer);
}

int FM_SDHost_read_sector(struct FM_SDHost *sd, uint32_t lba, void *buffer)
{
    return FM_SDHost_read(sd, lba, 1, buffer);
}

int FM_SDHost_write_sector(struct FM_SDHost *sd, uint32_t lba, const void *buffer)
{
    return FM_SDHost_write(sd, lba, 1, buffer);
}

int FM_SDHost_read(struct FM_SDHost *sd, uint32_t lba, uint32_t sectors,
                void *buffer)
{
    uint8_t *destination = buffer;

    if (sd == 0)
        return FM_SD_INVALID_ARGUMENT;
    if (!sd->initialized)
        return FM_SD_NOT_INITIALIZED;
    if (buffer == 0 || sectors == 0)
        return FM_SD_INVALID_ARGUMENT;
    if ((uint64_t)lba + sectors > sd->sector_count)
        return FM_SD_ADDRESS_RANGE;

    if (sectors == 1 || ((uintptr_t)buffer & 511u) != 0) {
        while (sectors != 0) {
            int result = FM_SDHost_pio_retry(sd, lba, destination);
            if (result != FM_SD_OK)
                return result;
            FM_SDHost_received(sd, destination, 1);
            ++lba;
            --sectors;
            destination += FM_SD_SECTOR_BYTES;
        }
        return FM_SD_OK;
    }

    /* Each part is its own command. Start the next one, then report the
     * finished one while the host transfers. */
    {
        const uint8_t *finished = destination;
        uint32_t finished_sectors = 0;
        while (sectors != 0) {
            uint32_t chunk = FM_SDProtocol_chunk((uintptr_t)destination);
            int result;
            if (chunk > sectors)
                chunk = sectors;
            FM_SDHost_dma_start(sd, lba, chunk, destination, 0);
            FM_SDHost_received(sd, finished, finished_sectors);
            result = FM_SDHost_dma_recover(sd,
                                        FM_SDHost_dma_finish(sd, chunk, destination, 0),
                                        lba, chunk, destination, 0);
            if (result != FM_SD_OK)
                return result;
            finished = destination;
            finished_sectors = chunk;
            lba += chunk;
            sectors -= chunk;
            destination += chunk * FM_SD_SECTOR_BYTES;
        }
        FM_SDHost_received(sd, finished, finished_sectors);
    }
    return FM_SD_OK;
}

int FM_SDHost_write(struct FM_SDHost *sd, uint32_t lba, uint32_t sectors,
                 const void *buffer)
{
    const uint8_t *source = buffer;

    if (sd == 0)
        return FM_SD_INVALID_ARGUMENT;
    if (!sd->initialized)
        return FM_SD_NOT_INITIALIZED;
    if (buffer == 0 || sectors == 0)
        return FM_SD_INVALID_ARGUMENT;
    if ((uint64_t)lba + sectors > sd->sector_count)
        return FM_SD_ADDRESS_RANGE;

    if (((uintptr_t)buffer & 511u) != 0) {
        while (sectors != 0) {
            int result;
            memcpy(sd->bounce, source, FM_SD_SECTOR_BYTES);
            result = FM_SDHost_dma_retry(sd, lba, 1, sd->bounce, 1);
            if (result != FM_SD_OK)
                return result;
            ++lba;
            --sectors;
            source += FM_SD_SECTOR_BYTES;
        }
        return FM_SD_OK;
    }

    while (sectors != 0) {
        uint32_t chunk = FM_SDProtocol_chunk((uintptr_t)source);
        int result;
        if (chunk > sectors)
            chunk = sectors;
        result = FM_SDHost_dma_retry(sd, lba, chunk, source, 1);
        if (result != FM_SD_OK)
            return result;
        lba += chunk;
        sectors -= chunk;
        source += chunk * FM_SD_SECTOR_BYTES;
    }
    return FM_SD_OK;
}
