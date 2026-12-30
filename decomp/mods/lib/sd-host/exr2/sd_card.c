/* SDHC/SDXC identification, capacity and four-bit bus setup. */
#include "private/fm_sd_internal.h"

static int exchange(void *context, uint32_t request, uint32_t argument, uint32_t *response)
{
    struct FM_SDHost *sd = context;
    uint16_t words[2];
    int result = FM_SDHost_command(sd, request, argument, response ? words : 0, response ? 2 : 0,
                                FM_SD_STATUS_COMMAND_COMPLETE, 0, 0);
    if (request == FM_SD_CMD8 && (result == FM_SD_TIMEOUT || result == FM_SD_COMMAND_ERROR))
        return FM_SD_UNSUPPORTED_CARD;
    if (result) return result;
    if (request == FM_SD_CMD0) sd->restore_default_function = 0;
    if (response) *response = (uint32_t)words[0] | ((uint32_t)words[1] << 16);
    if (request == FM_SD_ACMD41) {
        FM_SDHost_progress(sd, FM_SD_PROGRESS_ACMD41_RETRY, sd->last_normal_status, words[1]);
        if (!(*response & FM_SD_OCR_READY)) FM_SDHost_delay(sd, 10);
    }
    return FM_SD_OK;
}

static int read_response(void *context, uint32_t request, uint32_t argument, uint16_t *response)
{
    return FM_SDHost_command(context, request, argument, response, request == FM_SD_CMD9 ? 8 : 2,
                          FM_SD_STATUS_COMMAND_COMPLETE, 0, 0);
}

static int FM_SDHost_select(struct FM_SDHost *sd)
{
    uint32_t sectors;
    uint16_t host_control;
    int result = FM_SDProtocol_select(read_response, sd, &sd->rca, &sectors,
                                      FM_SD_CARD_ERROR, FM_SD_UNSUPPORTED_CARD);
    if (result) return result;

    host_control = FM_SDHost_read16(sd, FM_SD_HOST_CONTROL);
    FM_SDHost_write16(sd, FM_SD_HOST_CONTROL,
                   (uint16_t)((host_control & ~FM_SD_HOST_DMA_MASK) |
                              FM_SD_HOST_FOUR_BIT));

    result = FM_SDHost_host_clock(sd, sd->transfer_clock);
    if (result != FM_SD_OK)
        return result;

    result = FM_SDHost_check_transfer_state(sd);
    if (result != FM_SD_OK)
        return result;

    /* Leave the controller command-idle and both status halves clear, as a
     * stock re-initialization expects, with four-bit mode and the card
     * selected in Transfer state. */
    FM_SDHost_clear_status(sd);
    sd->sector_count = sectors;
    sd->initialized = 1;
    return FM_SD_OK;
}

int FM_SDHost_initialize(struct FM_SDHost *sd)
{
    int result;

    if (sd == 0 || sd->base == 0 || sd->delay == 0 || sd->poll_limit == 0)
        return FM_SD_INVALID_ARGUMENT;

    sd->initialized = 0;
    sd->sector_count = 0;
    sd->rca = 0;
    sd->high_capacity = 0;
    sd->fast = 0;

    result = FM_SDHost_host_reset(sd);
    if (result != FM_SD_OK)
        return result;
    /* The identification and transfer dividers assume the board's slow
     * parent clock; the reset has stopped the SD clock. */
    if (sd->parent_clock != 0)
        sd->parent_clock(sd->parent_clock_context, 0);
    FM_SDHost_host_setup(sd);
    result = FM_SDHost_host_clock(sd, sd->initialization_clock);
    if (result != FM_SD_OK)
        return result;

    if (!FM_SDHost_card_present(sd))
        return FM_SD_NO_CARD;

    result = FM_SDProtocol_powerUp(exchange, sd, FM_SD_UNSUPPORTED_CARD, FM_SD_TIMEOUT);
    if (result) return result;
    sd->high_capacity = 1;

    result = FM_SDHost_command(sd, FM_SD_CMD2, 0, 0, 0,
                            FM_SD_STATUS_COMMAND_COMPLETE, 0, 0);
    if (result != FM_SD_OK)
        return result;

    return FM_SDHost_select(sd);
}

int FM_SDHost_adopt(struct FM_SDHost *sd)
{
    uint32_t attempt;
    uint16_t clock;
    int result;

    if (sd == 0 || sd->base == 0 || sd->delay == 0 || sd->poll_limit == 0)
        return FM_SD_INVALID_ARGUMENT;
    sd->initialized = 0;
    sd->sector_count = 0;
    sd->rca = 0;
    sd->high_capacity = 0;
    if (!FM_SDHost_card_present(sd))
        return FM_SD_NO_CARD;
    /* An identified card has bus power and a running clock. */
    clock = FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL);
    if ((FM_SDHost_read16(sd, FM_SD_HOST_CONTROL) & FM_SD_HOST_POWER_VOLTAGE) !=
            FM_SD_HOST_POWER_VOLTAGE ||
        (clock & FM_SD_CLOCK_READY) != FM_SD_CLOCK_READY)
        return FM_SD_NOT_INITIALIZED;

    /* Drop whatever command or data the loader left behind; unlike the full
     * reset this keeps power, clock and the card's state. */
    FM_SDHost_write16(sd, FM_SD_TIMEOUT_RESET,
                   FM_SD_RESET_COMMAND | FM_SD_RESET_DATA);
    FM_SDHost_barrier();
    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        if ((FM_SDHost_read16(sd, FM_SD_TIMEOUT_RESET) & FM_SD_RESET_MASK) == 0)
            break;
        FM_SDHost_delay(sd, 1);
    }
    if (attempt == sd->poll_limit)
        return FM_SD_TIMEOUT;
    /* The transfer divider assumes the board's slow parent clock, which
     * changes only with the SD clock stopped. */
    FM_SDHost_write16(sd, FM_SD_CLOCK_CONTROL,
                   (uint16_t)(clock & ~FM_SD_CLOCK_SD_ENABLE));
    FM_SDHost_barrier();
    if (sd->parent_clock != 0) {
        sd->parent_clock(sd->parent_clock_context, 0);
        sd->fast = 0;
    }
    /* Same power and voltage; one-bit, default-speed host until ACMD6. */
    FM_SDHost_host_setup(sd);
    result = FM_SDHost_host_clock(sd, sd->transfer_clock);
    if (result != FM_SD_OK)
        return result;

    /* Only the selected card answers CMD7, and none answers RCA 0. */
    result = FM_SDHost_command(sd, FM_SD_CMD7_DESELECT, 0, 0, 0,
                            FM_SD_STATUS_COMMAND_COMPLETE, 0, 0);
    if (result != FM_SD_OK)
        return result;
    sd->high_capacity = 1;
    return FM_SDHost_select(sd);
}

int FM_SDHost_check_transfer_state(struct FM_SDHost *sd)
{
    uint16_t response[2];
    uint32_t value;
    int result = FM_SDHost_command(sd, FM_SD_CMD13, (uint32_t)sd->rca << 16,
                                response, 2,
                                FM_SD_STATUS_COMMAND_COMPLETE, 0, 0);
    if (result != FM_SD_OK)
        return result;
    value = (uint32_t)response[0] | ((uint32_t)response[1] << 16);
    return FM_SD_TRANSFER_STATE(value) ? FM_SD_OK : FM_SD_CARD_ERROR;
}

int FM_SDHost_resume(struct FM_SDHost *sd, uint16_t rca, uint32_t sector_count)
{
    int result;
    if (sd == 0 || sd->base == 0 || rca == 0 || sector_count == 0)
        return FM_SD_INVALID_ARGUMENT;
    sd->initialized = 0;
    if (!FM_SDHost_card_present(sd))
        return FM_SD_NO_CARD;
    if ((FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL) & FM_SD_CLOCK_READY) !=
        FM_SD_CLOCK_READY)
        return FM_SD_NOT_INITIALIZED;
    sd->rca = rca;
    sd->high_capacity = 1;
    result = FM_SDHost_check_transfer_state(sd);
    if (result != FM_SD_OK)
        return result;
    FM_SDHost_clear_status(sd);
    sd->sector_count = sector_count;
    sd->initialized = 1;
    return FM_SD_OK;
}
