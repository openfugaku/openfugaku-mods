#ifndef FM_STILL_XP5_TRACE_H
#define FM_STILL_XP5_TRACE_H

#include <stdbool.h>
#include <stdint.h>

#include "../dispatch.h"

/* Provider counters, read after a capture by walkthroughs and trials. Ticks are CNTVCT_EL0 ticks. The
 * run figures cover one picture: the last run and the longest since boot (saturating at 2^32 - 1). */
typedef struct {
    uint32_t hook_entries, no_visible_pass, busy;
    uint32_t qualification[FM_STILL_XP5_QUALIFICATION_COUNT];
    uint32_t initial_attribute_failure, remap_failure, runs_started, runs_finished;
    uint32_t timeouts, restore_failure;
    uint64_t entry, after_initial_check, after_remap, after_initial_clean;
    uint64_t after_lease, before_write, after_pass, after_clean, after_restore, exit;
    uint32_t committed_overruns;
    uint32_t last_run_ticks, max_run_ticks;
} FM_StillXP5Trace;

extern volatile FM_StillXP5Trace still_xp5_trace;

#endif
