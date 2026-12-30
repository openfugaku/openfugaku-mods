#ifndef FM_DEBUG_LOG_H
#define FM_DEBUG_LOG_H
/* The agent's text log: a ring the client reads by position. Any task; one
 * line at a time. No key, seed, passphrase or network name goes in. */
#include <stdint.h>

#define FM_DEBUG_LOG_BYTES 0x2000u

/* "tick text" or "tick text value" as one line. */
void FM_DebugLog_text(const char *text);
void FM_DebugLog_value(const char *text, int32_t value);
void FM_DebugLog_address(const char *text, uint64_t value);
/* Copy what follows position `*from`, moving it up when the ring has already
 * dropped that. Returns the bytes copied; `*from` is where they began. */
uint32_t FM_DebugLog_read(uint32_t *from, uint8_t *out, uint32_t bytes);
#endif
