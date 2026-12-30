#ifndef FM_BURST_STACK_REGISTRATION_H
#define FM_BURST_STACK_REGISTRATION_H
#include "x70_image_merge.h"
int FM_BurstStack_registrationReset(void);
int FM_BurstStack_registrationRetained(void);
/* Alignment workspace: taken with the shot's image planes, released with them.
 * Release refuses (-16) while stock still retains a registration. */
int FM_BurstStack_registrationReserve(void);
int FM_BurstStack_registrationRelease(void);
/* Stock retains the immutable first source outside the six averaging buffers.
 * Zero appends an aligned frame; REJECTED leaves the average unchanged. */
int FM_BurstStack_registerFrame(void *stage, struct x70_image_average *,
    const struct x70_image_plane *reference, const struct x70_image_plane *source);
#endif
