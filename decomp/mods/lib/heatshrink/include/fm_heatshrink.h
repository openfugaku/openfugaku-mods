#ifndef FM_HEATSHRINK_H
#define FM_HEATSHRINK_H

/* Fix the firmware configuration before the upstream header includes its
 * defaults. The decoder uses the window and lookahead; indexing only affects
 * encoder workspace and search. */
#define HEATSHRINK_CONFIG_H
#define HEATSHRINK_DYNAMIC_ALLOC 0
#define HEATSHRINK_STATIC_INPUT_BUFFER_SIZE 32
#define HEATSHRINK_STATIC_WINDOW_BITS 9
#define HEATSHRINK_STATIC_LOOKAHEAD_BITS 4
#define HEATSHRINK_DEBUGGING_LOGS 0
#define HEATSHRINK_USE_INDEX 1
#include "../../../../../repos/heatshrink/heatshrink_encoder.h"

#include "../../../../../repos/heatshrink/heatshrink_decoder.h"

#endif
