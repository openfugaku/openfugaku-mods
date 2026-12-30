#ifndef FM_SD_CONTROLLER_H
#define FM_SD_CONTROLLER_H
#include "../../include/fm_sd_host.h"

/* Register inputs and operations used by the bounded-wait fixture. */
#define FM_SD_RESPONSE 0x10u
#define FM_SD_PRESENT_STATE 0x24u
#define FM_SD_CLOCK_CONTROL 0x2cu
#define FM_SD_TIMEOUT_RESET 0x2eu
#define FM_SD_NORMAL_STATUS 0x30u
#define FM_SD_ERROR_STATUS 0x32u
#define FM_SD_CLOCK_STABLE 0x00000002u
#define FM_SD_CLOCK_SD_ENABLE 0x00000004u
int FM_SDHost_host_reset(struct FM_SDHost *sd);
int FM_SDHost_host_clock(struct FM_SDHost *sd, uint16_t setting);
#endif
