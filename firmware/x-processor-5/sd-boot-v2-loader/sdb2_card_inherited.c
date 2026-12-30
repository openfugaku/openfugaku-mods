/* The card start of the inherited-host build (the X-E5): its cold board sequence stopped on the
 * camera, so the host stays as the boot
 * ROM left it. The sequence is the SD boot v1 X-E5 loader's, shared with it:
 * setup_sd_board_inherited_host (sd-boot-v1-loader/board.c) and sd_card_initialize_inherited
 * (lib/marble-sd). */
#include "sdb2.h"
#include "board.h"
#include "sd_card.h"

int sdb2_card_start(struct sd_card *card, void (*delay)(void *context, uint32_t milliseconds))
{
    return sd_card_initialize_inherited(setup_sd_board_inherited_host(),
                                        (uint32_t)sdb2_binding.poll_limit, delay, 0, card).step
        != SD_INHERITED_READY;
}
