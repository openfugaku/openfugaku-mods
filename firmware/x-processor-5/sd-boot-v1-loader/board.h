#ifndef RECOVERY_SD_BOARD_H
#define RECOVERY_SD_BOARD_H
#include "sd_host.h"
struct setup_sd_operation {
    /* Kind 9 explicitly selects the X-H2 host continuation: address is the
     * SD0 root, mask is the RAM gate address, and value bounds each poll. */
    uint64_t address;
    uint32_t mask, value, kind, reserved;
};
#ifndef XP5_BOARD_OPERATIONS
#define XP5_BOARD_OPERATIONS 1
#endif
struct setup_sd_board {
    uint64_t host;
    uint32_t timeout_setting, count;
#if XP5_BOARD_OPERATIONS
    struct setup_sd_operation operations[48];
#endif
};
extern const struct setup_sd_board setup_sd_board;
struct setup_sd_host_prelude {
    uint32_t count, reserved;
    struct setup_sd_operation operations[16];
};
extern const struct setup_sd_host_prelude setup_sd_host_prelude;
/* Optional ordered root-host setups for one boot. Count 0 runs the stock
 * setup once; otherwise each entry runs root setup and card setup in turn
 * until one card setup succeeds. Times are milliseconds. */
struct setup_sd_host_variant {
    uint32_t identification_divider, clock_configuration_field;
    uint32_t power_off_ms, power_on_ms, clock_on_ms, reserved;
};
struct setup_sd_host_variants {
    uint32_t count, reserved;
    struct setup_sd_host_variant variants[8];
};
extern const struct setup_sd_host_variants setup_sd_host_variants;
/* Stop 5 reads these ranges of 32-bit words after the CRC match and writes
 * them to the card's FFRESULT.BIN, file_bytes long (handoff_result.h). */
struct setup_sd_handoff_range {
    uint64_t address;
    uint32_t words, reserved;
};
struct setup_sd_handoff_ranges {
    uint32_t count, file_bytes;
    struct setup_sd_handoff_range ranges[64];
};
extern const struct setup_sd_handoff_ranges setup_sd_handoff_ranges;
/* Group 0 SGI 0 target list (Aff0 bits 1-3) sent once the image is in place,
 * so cores parked in the boot ROM wake into the image before the boot core
 * runs it. Zero sends none. */
struct setup_sd_secondary_release {
    uint64_t targets;
};
extern const struct setup_sd_secondary_release setup_sd_secondary_release;
extern volatile uint32_t setup_sd_host_observation_first[3];
typedef void (*sd_board_probe_fn)(void);
int setup_sd_board_initialize(sd_wait_fn delay, void *context, uint32_t startup_ticks,
                              sd_board_probe_fn before_final_rmw_read,
                              sd_board_probe_fn after_final_rmw_read);
uintptr_t setup_sd_board_host(void);
/* The host, with the X-E5's SD clock gate and reset released if they were off. */
uintptr_t setup_sd_board_inherited_host(void);
int setup_sd_board_host_initialize(sd_wait_fn delay, void *context);
int setup_sd_board_host_prelude(sd_wait_fn delay, void *context);
int setup_sd_board_root_initialize(const struct setup_sd_host_variant *variant,
                                   sd_wait_fn delay, void *context);
#endif
