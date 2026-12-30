#ifndef FM_DEBUG_RANDOMNESS_H
#define FM_DEBUG_RANDOMNESS_H
/* Random numbers for TLS, from a secret seed on the SD card that every start
 * replaces: the camera has no other dependable source. Worker only. */
#include <stdint.h>

/* 0 when numbers can be drawn. Replaces the seed once a start. */
int FM_DebugRandomness_prepare(void);
/* FM_PskTlsConfig's entropy source. */
int FM_DebugRandomness_draw(void *context, uint8_t *out, uint32_t bytes);
/* Mix in a client's random bytes, once a start; nonzero when the SD card did not take them. */
int FM_DebugRandomness_add(const uint8_t bytes[32]);
int FM_DebugRandomness_added(void);
const uint8_t *FM_DebugRandomness_startNumber(void); /* 16 bytes, made at this start */
#endif
