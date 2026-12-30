/* Zero templates the packager fills; a separate unit so no code folds them. */
#include "sdb2.h"
#include "board.h"

volatile struct sdb2_binding sdb2_binding = {.abi = SDB2_BINDING_ABI};
const struct setup_sd_board setup_sd_board = {0};
const struct setup_sd_host_prelude setup_sd_host_prelude = {0};
