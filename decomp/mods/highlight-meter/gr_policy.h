#ifndef HIGHLIGHT_GR_POLICY_H
#define HIGHLIGHT_GR_POLICY_H
#include "x70_metering.h"

/* Firmware-independent GR policy. Adapters supply complete, coordinate-matched
 * samples and keep added selection flags out of native settings/messages. */
int highlight_gr_policy_active(unsigned int mode);
int highlight_gr_policy_replace(const struct metering_sample *sample,
                                struct metering_result *result);
#endif
