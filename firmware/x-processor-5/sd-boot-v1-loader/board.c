/* Board effects are explicit catalog inputs, applied in their declared order.
 * Kinds: 0 write a word; 1 masked word update; 2 wait value units, or the
 * startup delay when value is 0; 3 masked halfword update; 4 poll a halfword
 * until its masked bits equal value (1,000 tries); 5 masked update of a word
 * written back as a halfword; 6 wait value units; 7 set mask in a halfword,
 * then poll its bit 1 for value tries; 8 record a word in
 * setup_sd_host_observation_first[value]; 9 the X-H2 host continuation
 * (xh2_host.c); 10 poll a word until its masked bits equal value
 * (1,000 tries). */
#include "board.h"
#include "xh2_host.h"
volatile uint32_t setup_sd_host_observation_first[3];

static int apply_operations(const struct setup_sd_operation *operations,
                            uint32_t count, uint32_t capacity, sd_wait_fn delay,
                            void *context, uint32_t startup_ticks,
                            sd_board_probe_fn before_final_rmw_read,
                            sd_board_probe_fn after_final_rmw_read)
{
    if (!delay || count > capacity) return SD_HOST_INVALID_ARGUMENT;
    for (uint32_t i = 0; i < count; ++i) {
        const struct setup_sd_operation *op = &operations[i];
        volatile uint32_t *address = (volatile uint32_t *)(uintptr_t)op->address;
        if (op->kind == 0) *address = op->value;
        else if (op->kind == 1) {
            if (before_final_rmw_read && i + 1 == count)
                before_final_rmw_read();
            uint32_t previous = *address;
            if (after_final_rmw_read && i + 1 == count)
                after_final_rmw_read();
            *address = (previous & ~op->mask) | (op->value & op->mask);
        }
        else if (op->kind == 2) delay(context, op->value ? op->value : startup_ticks);
        else if (op->kind == 3) {
            volatile uint16_t *half = (volatile uint16_t *)(uintptr_t)op->address;
            *half = (uint16_t)((*half & ~op->mask) | (op->value & op->mask));
        } else if (op->kind == 4) {
            volatile uint16_t *half = (volatile uint16_t *)(uintptr_t)op->address;
            uint32_t attempt;
            for (attempt = 0; attempt < 1000; ++attempt) {
                if ((*half & op->mask) == op->value) break;
                delay(context, 1);
            }
            if (attempt == 1000) return SD_HOST_HANDSHAKE_TIMEOUT;
        } else if (op->kind == 5) {
            uint32_t value = *address;
            volatile uint16_t *half = (volatile uint16_t *)(uintptr_t)op->address;
            *half = (uint16_t)((value & ~op->mask) | (op->value & op->mask));
        } else if (op->kind == 6) delay(context, op->value);
        else if (op->kind == 7) {
            /* Halfword handshake: set mask, poll ready bit 1 for value tries. */
            volatile uint16_t *half = (volatile uint16_t *)(uintptr_t)op->address;
            *half = *half | (uint16_t)op->mask;
            uint32_t attempt;
            for (attempt = 0; attempt < op->value; ++attempt) {
                if ((*half & 2u) != 0) break;
                delay(context, 1);
            }
            if (attempt == op->value) return SD_HOST_BOARD_HANDSHAKE_TIMEOUT;
        }
        else if (op->kind == 8) {
            if (op->value >= 3 || op->mask != 0) return SD_HOST_INVALID_ARGUMENT;
            setup_sd_host_observation_first[op->value] = *address;
        }
        else if (op->kind == 9) {
            int result = xp5_xh2_host_continue(op->address, op->mask,
                                                op->value, delay, context);
            if (result != SD_HOST_OK) return result;
        }
        else if (op->kind == 10) {
            uint32_t attempt;
            for (attempt = 0; attempt < 1000; ++attempt) {
                if ((*address & op->mask) == op->value) break;
                delay(context, 1);
            }
            if (attempt == 1000) return SD_HOST_HANDSHAKE_TIMEOUT;
        }
        else return SD_HOST_INVALID_ARGUMENT;
    }
    return SD_HOST_OK;
}
#if XP5_BOARD_OPERATIONS
int setup_sd_board_initialize(sd_wait_fn delay, void *context, uint32_t startup_ticks,
                              sd_board_probe_fn before_final_rmw_read,
                              sd_board_probe_fn after_final_rmw_read)
{
    return apply_operations(setup_sd_board.operations, setup_sd_board.count, 48,
        delay, context, startup_ticks, before_final_rmw_read, after_final_rmw_read);
}
#endif
uintptr_t setup_sd_board_host(void) { return (uintptr_t)setup_sd_board.host; }
/* The X-E5's SD host as the boot ROM left it (its cold board sequence stopped on the camera):
 * the SD clock gate and reset release are
 * set again if they are off. Both XP5 card loaders start the X-E5's card with this and
 * sd_card_initialize_inherited (lib/marble-sd). */
uintptr_t setup_sd_board_inherited_host(void)
{
    volatile uint32_t *gate = (volatile uint32_t *)(uintptr_t)0xff90c32c;
    volatile uint32_t *reset = (volatile uint32_t *)(uintptr_t)0xff90c940;
    if ((*gate & 0x7fu) != 0x7fu) *gate |= 0x7fu;
    if ((*reset & 1u) == 0) *reset |= 1u;
    return setup_sd_board_host();
}
int setup_sd_board_host_prelude(sd_wait_fn delay, void *context)
{
    return apply_operations(setup_sd_host_prelude.operations,
        setup_sd_host_prelude.count, 16, delay, context, 0, 0, 0);
}
int setup_sd_board_root_initialize(const struct setup_sd_host_variant *variant,
                                   sd_wait_fn delay, void *context)
{
    /* The loader's delay callback counts milliseconds. */
    struct sd_host_setup setup = {
        (uint16_t)setup_sd_board.timeout_setting,
        (uint16_t)variant->identification_divider,
        variant->clock_configuration_field,
        variant->power_off_ms, variant->power_on_ms, variant->clock_on_ms,
    };
    return sd_host_initialize_registers(setup_sd_board_host(), &setup,
                                        delay, delay, context);
}
int setup_sd_board_host_initialize(sd_wait_fn delay, void *context)
{
    int result = setup_sd_board_host_prelude(delay, context);
    if (result != SD_HOST_OK) return result;
    struct sd_host_setup setup =
        SD_HOST_STOCK_SETUP((uint16_t)setup_sd_board.timeout_setting);
    return sd_host_initialize_registers(setup_sd_board_host(), &setup,
                                        delay, delay, context);
}
