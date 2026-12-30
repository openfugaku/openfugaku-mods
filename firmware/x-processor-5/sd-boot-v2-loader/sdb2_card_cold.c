/* The card start of the default build: the board sequence and host setup from the binding. */
#include "sdb2.h"
#include "board.h"
#include "sd_card.h"

int sdb2_card_start(struct sd_card *card, void (*delay)(void *context, uint32_t milliseconds))
{
    return setup_sd_board_initialize(delay, 0, (uint32_t)sdb2_binding.startup_ms, 0, 0)
        || setup_sd_board_host_initialize(delay, 0)
        || sd_card_initialize(setup_sd_board_host(), (uint32_t)sdb2_binding.poll_limit,
                              delay, 0, card, 0, 0);
}
