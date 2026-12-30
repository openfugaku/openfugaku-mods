/* EXR II SD0 register access, controller reset/clock and command polling. */
#include <string.h>
#include "private/fm_sd_internal.h"

void FM_SDHost_delay(struct FM_SDHost *sd, uint32_t units)
{
    if (units == 0)
        units = 1;
    sd->delay(sd->delay_context, units);
}

void FM_SDHost_clear_status(struct FM_SDHost *sd)
{
    FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS, 0xffffu);
    FM_SDHost_write16(sd, FM_SD_ERROR_STATUS, 0xffffu);
    FM_SDHost_barrier();
}

int FM_SDHost_configure(struct FM_SDHost *sd, uintptr_t base,
                     uint16_t initialization_clock, uint16_t transfer_clock,
                     uint32_t poll_limit, FM_SDHost_delay_fn delay,
                     void *delay_context)
{
    if (sd == 0)
        return FM_SD_INVALID_ARGUMENT;
    memset(sd, 0, sizeof *sd);
    sd->last_command = 63u;
    if (base == 0 || poll_limit == 0 || delay == 0)
        return FM_SD_INVALID_ARGUMENT;
    sd->base = base;
    sd->initialization_clock = (uint16_t)(initialization_clock & 0xffc0u);
    sd->transfer_clock = (uint16_t)(transfer_clock & 0xffc0u);
    sd->poll_limit = poll_limit;
    sd->delay = delay;
    sd->delay_context = delay_context;
    return FM_SD_OK;
}

int FM_SDHost_card_present(struct FM_SDHost *sd)
{
    return (FM_SDHost_read32(sd, FM_SD_PRESENT_STATE) &
            FM_SD_PRESENT_INSERTED) != 0;
}

int FM_SDHost_host_reset(struct FM_SDHost *sd)
{
    uint32_t attempt;
    uint16_t reset;
    uint32_t present;

    FM_SDHost_progress(sd, FM_SD_PROGRESS_RESET, 0, FM_SD_RESET_ALL);
    FM_SDHost_write16(sd, FM_SD_TIMEOUT_RESET, FM_SD_RESET_ALL);
    FM_SDHost_barrier();
    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        reset = FM_SDHost_read16(sd, FM_SD_TIMEOUT_RESET);
        FM_SDHost_progress(sd, FM_SD_PROGRESS_RESET, 0, reset);
        if ((reset & FM_SD_RESET_MASK) == 0)
            break;
        FM_SDHost_delay(sd, 1);
    }
    if (attempt == sd->poll_limit)
        return FM_SD_TIMEOUT;

    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        present = FM_SDHost_read32(sd, FM_SD_PRESENT_STATE);
        FM_SDHost_progress(sd, FM_SD_PROGRESS_INHIBIT, 0, present);
        if ((present & 3u) == 0)
            return FM_SD_OK;
        FM_SDHost_delay(sd, 1);
    }
    return FM_SD_TIMEOUT;
}

int FM_SDHost_host_clock(struct FM_SDHost *sd, uint16_t setting)
{
    uint16_t current;
    uint16_t value;
    uint32_t attempt;

    current = FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL);
    /* ROM sd_clock_enable (0x800010ac): clear the SD-clock-enable bit, keep
     * the inherited low six bits, install the divider and start the clock. */
    value = (uint16_t)((current & ~FM_SD_CLOCK_SD_ENABLE) & 0x003fu);
    value |= (uint16_t)(setting & 0xffc0u);
    FM_SDHost_write16(sd, FM_SD_CLOCK_CONTROL, value);
    FM_SDHost_write16(sd, FM_SD_CLOCK_CONTROL,
                   (uint16_t)(value | FM_SD_CLOCK_ENABLE));
    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        current = FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL);
        FM_SDHost_progress(sd, FM_SD_PROGRESS_CLOCK_STABLE, 0, current);
        if ((current & FM_SD_CLOCK_STABLE) != 0)
            break;
        FM_SDHost_delay(sd, 1);
    }
    if (attempt == sd->poll_limit)
        return FM_SD_TIMEOUT;

    FM_SDHost_write16(sd, FM_SD_CLOCK_CONTROL,
                   (uint16_t)(value | FM_SD_CLOCK_ENABLE |
                              FM_SD_CLOCK_SD_ENABLE));
    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        current = FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL);
        FM_SDHost_progress(sd, FM_SD_PROGRESS_CLOCK_READY, 0, current);
        if ((current & FM_SD_CLOCK_READY) == FM_SD_CLOCK_READY)
            return FM_SD_OK;
        FM_SDHost_delay(sd, 1);
    }
    return FM_SD_TIMEOUT;
}

int FM_SDHost_host_setup(struct FM_SDHost *sd)
{
    /* Power and the stock voltage field, then the stock timeout value. */
    FM_SDHost_write16(sd, FM_SD_HOST_CONTROL, FM_SD_HOST_POWER_VOLTAGE);
    FM_SDHost_write16(sd, FM_SD_TIMEOUT_RESET, FM_SD_TIMEOUT_VALUE);
    FM_SDHost_write16(sd, FM_SD_BLOCK_SIZE,
                   (uint16_t)FM_SD_BLOCK_SIZE_WORD);
    FM_SDHost_write16(sd, FM_SD_BLOCK_COUNT, 0);
    /* Data completion is polled; leave both signal enables clear so the
     * controller output can never assert an interrupt. */
    FM_SDHost_write16(sd, FM_SD_NORMAL_SIGNAL_ENABLE, 0);
    FM_SDHost_write16(sd, FM_SD_ERROR_SIGNAL_ENABLE, 0);
    FM_SDHost_write16(sd, FM_SD_NORMAL_STATUS_ENABLE,
                   FM_SD_STATUS_COMMAND_COMPLETE | FM_SD_STATUS_TRANSFER_COMPLETE);
    FM_SDHost_write16(sd, FM_SD_ERROR_STATUS_ENABLE, 0x17ffu);
    FM_SDHost_clear_status(sd);
    return FM_SD_OK;
}

int FM_SDHost_command(struct FM_SDHost *sd, uint32_t request, uint32_t argument,
                   uint16_t *response, uint32_t response_words,
                   uint16_t required, uint16_t *normal, uint16_t *error)
{
    uint16_t normal_value = 0;
    uint16_t error_value = 0;
    uint32_t attempt;

    if (sd == 0 || sd->base == 0 || sd->delay == 0)
        return FM_SD_INVALID_ARGUMENT;
    if (response_words > 8)
        return FM_SD_INVALID_ARGUMENT;

    sd->last_command = (uint8_t)((request >> 24) & 63u);
    sd->last_normal_status = 0;
    sd->last_error_status = 0;
    FM_SDHost_progress(sd, FM_SD_PROGRESS_COMMAND_ISSUE, 0, 0);
    FM_SDHost_clear_status(sd);
    FM_SDHost_write32(sd, FM_SD_ARGUMENT, argument);
    FM_SDHost_barrier();
    FM_SDHost_write32(sd, FM_SD_TRANSFER_COMMAND, request);
    FM_SDHost_barrier();
    FM_SDHost_progress(sd, FM_SD_PROGRESS_COMMAND_WAIT, 0, 0);

    for (attempt = 0; attempt < sd->poll_limit; ++attempt) {
        normal_value = FM_SDHost_read16(sd, FM_SD_NORMAL_STATUS);
        error_value = FM_SDHost_read16(sd, FM_SD_ERROR_STATUS);
        FM_SDHost_progress(sd, FM_SD_PROGRESS_COMMAND_WAIT, normal_value, error_value);
        if (error_value != 0 || (normal_value & FM_SD_STATUS_ERROR) != 0)
            break;
        if ((normal_value & required) == required)
            break;
        FM_SDHost_delay(sd, 1);
    }

    sd->last_normal_status = normal_value;
    sd->last_error_status = error_value;
    if (normal != 0)
        *normal = normal_value;
    if (error != 0)
        *error = error_value;

    if (error_value != 0 || (normal_value & FM_SD_STATUS_ERROR) != 0) {
        if ((error_value & FM_SD_ERROR_DATA_CRC) != 0)
            return FM_SD_DATA_ERROR;
        if ((error_value & FM_SD_ERROR_COMMAND_TIMEOUT) != 0) {
            if (!FM_SDHost_card_present(sd))
                return FM_SD_NO_CARD;
            return FM_SD_TIMEOUT;
        }
        return FM_SD_COMMAND_ERROR;
    }
    if ((normal_value & required) != required)
        return FM_SD_TIMEOUT;

    if (response != 0) {
        uint32_t index;
        for (index = 0; index < response_words; ++index)
            response[index] =
                FM_SDHost_read16(sd, FM_SD_RESPONSE + 2u * index);
    }
    return FM_SD_OK;
}

void FM_SDHost_host_state(struct FM_SDHost *sd, uint32_t state[6])
{
    if (sd == 0 || state == 0)
        return;
    state[0] = FM_SDHost_read32(sd, FM_SD_PRESENT_STATE);
    state[1] = FM_SDHost_read16(sd, FM_SD_HOST_CONTROL);
    state[2] = FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL);
    state[3] = FM_SDHost_read16(sd, FM_SD_NORMAL_STATUS);
    state[4] = FM_SDHost_read16(sd, FM_SD_ERROR_STATUS);
    state[5] = FM_SDHost_read16(sd, FM_SD_BLOCK_SIZE);
}

/* Change the parent clock only while the SD clock is stopped. */
static int FM_SDHost_switch_clock(struct FM_SDHost *sd, int fast, uint16_t setting)
{
    uint16_t current = FM_SDHost_read16(sd, FM_SD_CLOCK_CONTROL);
    FM_SDHost_write16(sd, FM_SD_CLOCK_CONTROL,
                   (uint16_t)(current & ~FM_SD_CLOCK_SD_ENABLE));
    FM_SDHost_barrier();
    if (!fast)
        FM_SDHost_write16(sd, FM_SD_HOST_CONTROL,
                       FM_SDHost_read16(sd, FM_SD_HOST_CONTROL) &
                       ~FM_SD_HOST_HIGH_SPEED);
    if (sd->parent_clock != 0)
        sd->parent_clock(sd->parent_clock_context, fast);
    FM_SDHost_barrier();
    sd->fast = (uint8_t)(fast != 0);
    return FM_SDHost_host_clock(sd, setting);
}

int FM_SDHost_slow_clock(struct FM_SDHost *sd)
{
    if (!sd->fast)
        return FM_SD_OK;
    return FM_SDHost_switch_clock(sd, 0, sd->transfer_clock);
}

int FM_SDHost_high_speed(struct FM_SDHost *sd, uint16_t setting,
                      FM_SDHost_parent_clock_fn parent_clock, void *context)
{
    int result;
    if (sd == 0)
        return FM_SD_INVALID_ARGUMENT;
    if (!sd->initialized)
        return FM_SD_NOT_INITIALIZED;
    sd->parent_clock = parent_clock;
    sd->parent_clock_context = context;
    /* Also normalize an inherited stage-2 host: configure clears our fast
     * flag, but resume deliberately preserves the hardware mode. */
    result = FM_SDHost_switch_clock(sd, 0, sd->transfer_clock);
    if (result == FM_SD_OK)
        result = FM_SDHost_switch_function(sd, 1u);
    if (result == FM_SD_OK) {
        sd->restore_default_function = 1;
        result = FM_SDHost_switch_function(sd, 0x80fffff1u);
    }
    if (result != FM_SD_OK)
        return result;
    FM_SDHost_write16(sd, FM_SD_HOST_CONTROL,
                   FM_SDHost_read16(sd, FM_SD_HOST_CONTROL) |
                   FM_SD_HOST_HIGH_SPEED);
    result = FM_SDHost_switch_clock(sd, 1, setting);
    if (result == FM_SD_OK)
        result = FM_SDHost_check_transfer_state(sd);
    if (result != FM_SD_OK)
        (void)FM_SDHost_slow_clock(sd);
    return result;
}

int FM_SDHost_default_speed(struct FM_SDHost *sd)
{
    if (sd == 0)
        return FM_SD_INVALID_ARGUMENT;
    if (!sd->initialized)
        return FM_SD_NOT_INITIALIZED;

    int result = FM_SDHost_switch_clock(sd, 0, sd->transfer_clock);
    if (result == FM_SD_OK && sd->restore_default_function) {
        result = FM_SDHost_switch_function(sd, 0x80fffff0u);
        if (result == FM_SD_OK)
            sd->restore_default_function = 0;
    }
    return result;
}
