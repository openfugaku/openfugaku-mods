#ifndef SD_HOST_H
#define SD_HOST_H

#include <stdint.h>

enum sd_host_result {
    SD_HOST_OK = 0,
    SD_HOST_INVALID_ARGUMENT = -1,
    SD_HOST_CLOCK_TIMEOUT = -2,
    SD_HOST_HANDSHAKE_TIMEOUT = -3,
    SD_HOST_RESET_TIMEOUT = -4,
    SD_HOST_BOARD_HANDSHAKE_TIMEOUT = -5,
};

#include "fm_sd_session.h"

/*
 * Controller timing for sd_host_initialize_registers(). Ticks use the delay
 * callback's unit. clock_configuration_field is written to bits 10:9 of
 * 0x1e0, or SD_HOST_KEEP_CLOCK_CONFIGURATION leaves those bits unchanged.
 * A nonzero power_off_ticks turns bus power off for that long before
 * turning it on.
 */
struct sd_host_setup {
    uint16_t timeout_setting;
    uint16_t identification_divider;
    uint32_t clock_configuration_field;
    uint32_t power_off_ticks;
    uint32_t power_on_ticks;
    uint32_t clock_on_ticks;
};

#define SD_HOST_KEEP_CLOCK_CONFIGURATION 0xffffffffu
/* Stock sd_controller_initialize(): divider 0xfa, 0x1e0 field 2, 5 ticks
 * between power on and the SD clock, no wait before the first command. */
#define SD_HOST_STOCK_SETUP(timeout) \
    ((struct sd_host_setup){ (timeout), 0xfau, 2u, 0u, 5u, 0u })

/*
 * Apply the controller-register portion of stock sd_controller_initialize().
 * Board power and routing must already be prepared.
 */
int sd_host_initialize_registers(uintptr_t host_base,
                                 const struct sd_host_setup *setup,
                                 sd_wait_fn delay_ticks,
                                 sd_wait_fn handshake_wait,
                                 void *delay_context);

/* Reset the command and data lines as the stock recovery helper does. */
int sd_host_reset_lines(uintptr_t host_base,
                            sd_wait_fn delay_ticks,
                            void *delay_context);

#endif
