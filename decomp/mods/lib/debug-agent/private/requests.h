#ifndef FM_DEBUG_REQUESTS_H
#define FM_DEBUG_REQUESTS_H
#include <stdint.h>

#include "agent.h"
#include "protocol.h"

/* Answer one request. `in` holds request->size bytes and a zero after them;
 * `out` takes at most FM_DEBUG_DATA_BYTES. Returns an FM_DebugStatus. */
uint32_t FM_DebugRequests_answer(const FM_DebugRequest *request, uint8_t *in, uint8_t *out, uint32_t *size,
                                 uint64_t *value);
#endif
