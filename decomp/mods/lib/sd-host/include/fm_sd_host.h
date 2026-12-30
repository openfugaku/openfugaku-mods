/* Boot SD host and SDHC/SDXC session. The caller owns the controller state. */
#ifndef FM_SD_H
#define FM_SD_H

#include <stdint.h>

enum FM_SDHost_result {
    FM_SD_OK = 0,
    FM_SD_INVALID_ARGUMENT = -1,
    FM_SD_TIMEOUT = -2,
    FM_SD_COMMAND_ERROR = -3,
    FM_SD_DATA_ERROR = -4,
    FM_SD_CARD_ERROR = -5,
    FM_SD_NO_CARD = -6,
    FM_SD_ADDRESS_RANGE = -7,
    FM_SD_UNSUPPORTED_CARD = -8,
    FM_SD_NOT_INITIALIZED = -9,
};

/* One bounded-poll delay unit. The caller supplies the camera's tick or
 * busy-wait implementation; the driver never sleeps, waits on an RTOS object
 * or enables a controller interrupt. */
typedef void (*FM_SDHost_delay_fn)(void *context, uint32_t units);

/* Optional bounded-poll observer. `value` is the current wait register or,
 * for command polling, error status; normal is the normal interrupt status. */
enum FM_SDHost_progress_point {
    FM_SD_PROGRESS_COMMAND_ISSUE = 0,
    FM_SD_PROGRESS_COMMAND_WAIT = 1,
    FM_SD_PROGRESS_RESET = 2,
    FM_SD_PROGRESS_INHIBIT = 3,
    FM_SD_PROGRESS_CLOCK_STABLE = 4,
    FM_SD_PROGRESS_CLOCK_READY = 5,
    FM_SD_PROGRESS_ACMD41_RETRY = 6,
};
typedef void (*FM_SDHost_progress_fn)(void *context, enum FM_SDHost_progress_point point,
                                   uint8_t command, uint16_t normal, uint32_t value);
/* Board hook that selects the host's parent clock while the SD clock is
 * stopped: fast nonzero for the fast transfer setting, zero for the setting
 * the identification and transfer dividers of FM_SDHost_configure assume. */
typedef void (*FM_SDHost_parent_clock_fn)(void *context, int fast);
/* Optional read observer, called with each part of a read's buffer once its
 * sectors are in memory and coherent, in buffer order. While it runs for one
 * part of a multi-part SDMA read the next part is already transferring, so
 * its work overlaps the transfer. It must not use the driver. */
typedef void (*FM_SDHost_received_fn)(void *context, const void *data,
                                   uint32_t bytes);

struct FM_SDHost {
    uintptr_t base;
    uint32_t poll_limit;
    FM_SDHost_delay_fn delay;
    void *delay_context;
    FM_SDHost_progress_fn progress;
    void *progress_context;
    uint32_t sector_count;
    uint16_t initialization_clock;
    uint16_t transfer_clock;
    uint16_t rca;
    uint8_t high_capacity;
    uint8_t initialized;
    /* Set by FM_SDHost_high_speed; cleared when a transfer error drops back to
     * transfer_clock. */
    uint8_t fast;
    /* A function-1 switch may have reached the card even on timeout. */
    uint8_t restore_default_function;
    FM_SDHost_parent_clock_fn parent_clock;
    void *parent_clock_context;
    FM_SDHost_received_fn received;
    void *received_context;
    /* Last completed or failed polled command, including status before any
     * later status clear. A command of 63 means no command was issued. */
    uint8_t last_command;
    uint16_t last_normal_status;
    uint16_t last_error_status;
    /* Aligned staging sector for callers whose buffer is not 512-byte
     * aligned, and for the controller's SDMA address requirement. */
    uint8_t bounce[512] __attribute__((aligned(512)));
};

/* Store the host base and board-selected clock dividers. initialization_clock
 * and transfer_clock are SDHCI clock-control divider bits (bits 6-15); the
 * driver preserves the inherited low bits and adds the internal-clock-enable
 * and SD-clock-enable bits. Board setup (pad route, parent clock and power
 * gate) must already have run. Clears every other field, including the bounce
 * buffer. */
int FM_SDHost_configure(struct FM_SDHost *sd, uintptr_t base,
                     uint16_t initialization_clock, uint16_t transfer_clock,
                     uint32_t poll_limit, FM_SDHost_delay_fn delay,
                     void *delay_context);

/* Reset the controller, apply its clock and power, then identify an SDHC or
 * SDXC card, select it and enter four-bit transfer mode at 512-byte blocks.
 * Safe to call again after use; stock SD initialization can follow it. */
int FM_SDHost_initialize(struct FM_SDHost *sd);

/* Adopt a card an earlier loader identified and left powered, in Stand-by
 * or Transfer state, as the EXR II boot ROM's SD loader leaves it for stage
 * 2. Keeps bus power, so the card needs no CMD0 or ACMD41 power-up: on the
 * transfer clock it deselects with CMD7(0), asks for a new RCA with CMD3
 * (legal in Stand-by), reads the CSD, selects the card and sets 512-byte
 * blocks and the four-bit bus. Call after FM_SDHost_configure; a failure leaves
 * the driver uninitialized, and FM_SDHost_initialize can follow. */
int FM_SDHost_adopt(struct FM_SDHost *sd);

/* Adopt a card that this driver already initialized and left selected in
 * Transfer state, as stage 2 hands it to stage 3: the controller keeps its
 * clock, bus width and block size. Checks the card with CMD13 and needs no
 * other command. Call after FM_SDHost_configure; a failure leaves the driver
 * uninitialized, and FM_SDHost_initialize can follow. */
int FM_SDHost_resume(struct FM_SDHost *sd, uint16_t rca, uint32_t sector_count);
/* Negotiate SD high speed with CMD6 query and group 1 function 1 switch,
 * requiring the returned status to select function 1. Starts at the slow
 * clock (including a resumed host), then sets host high-speed bit 2 and
 * installs the board's high-speed parent/divider. Does not change pad timing.
 * A failed switch stays slow and returns its error; a failed fast transfer
 * clears host high speed, restores transfer_clock and retries once. Requires
 * an initialized SD card. A null parent_clock keeps the existing parent;
 * otherwise the callback runs only with the SD clock stopped. */
int FM_SDHost_high_speed(struct FM_SDHost *sd, uint16_t setting,
                      FM_SDHost_parent_clock_fn parent_clock, void *context);
/* Restore the default-speed divider, host timing and card function after
 * attempting high speed. Call before handing the card to another driver. */
int FM_SDHost_default_speed(struct FM_SDHost *sd);
/* Read or write 512-byte sectors. A one-sector read uses CMD17 PIO; other
 * reads and every write use SDMA, split at 512 KiB boundaries, and a read
 * reports each finished part to `received` while the next one transfers. Buffers may
 * be any byte alignment; an unaligned write is staged through the driver's
 * aligned bounce sector. SDMA cleans and invalidates the buffer's data-cache
 * lines around each transfer, so cached buffers are coherent. */
int FM_SDHost_read(struct FM_SDHost *sd, uint32_t lba, uint32_t sectors, void *buffer);
int FM_SDHost_write(struct FM_SDHost *sd, uint32_t lba, uint32_t sectors,
                 const void *buffer);

int FM_SDHost_read_sector(struct FM_SDHost *sd, uint32_t lba, void *buffer);
int FM_SDHost_write_sector(struct FM_SDHost *sd, uint32_t lba, const void *buffer);

int FM_SDHost_card_present(struct FM_SDHost *sd);

/* Read-only snapshot for diagnostics and re-initialization checks:
 * [0] present state, [1] host control, [2] clock control, [3] normal status,
 * [4] error status, [5] block size. */
void FM_SDHost_host_state(struct FM_SDHost *sd, uint32_t state[6]);

#endif
