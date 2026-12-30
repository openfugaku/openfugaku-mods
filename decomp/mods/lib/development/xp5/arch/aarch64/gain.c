#include "api.h"
#include "x70mod.h"
#include "fm_event.h"
#include "../../../include/fm_still_noise.h"

/* The stock package checks these imports against locate.py even when
 * a target has no preexisting declarations for the same functions. */
extern void processing_parameters_build(void *out, const void *context);
extern int still_nr_group1(void *context, void *out);
extern uint64_t cfg_read(uint64_t key);
extern const uint32_t still_nr_normal_keys[9];
extern void *tx_thread_identify(void);

FM_EVENT_DEFINE(FM_StillNoiseGain);

/* Both live view and still development run group 1. Only the still caller
 * publishes an override, scoped to its ThreadX task across core changes.
 * An overlapping second development keeps stock behavior. */
static void *owner;
static unsigned int selected_gain;

static int develop(void *context, void *out)
{
    int gain = -1;
    FM_StillNoiseGain_emit(&(struct FM_StillNoiseGain){&gain});
    void *task = gain >= 0 && gain <= 255 ? tx_thread_identify() : NULL;
    void *empty = NULL;
    if (!task || !__atomic_compare_exchange_n(&owner, &empty, task, false,
                                              __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
        return still_nr_group1(context, out);
    selected_gain = (unsigned int)gain;
    int result = still_nr_group1(context, out);
    __atomic_store_n(&owner, NULL, __ATOMIC_RELEASE);
    return result;
}
FM_HOOK_CALL(processing_parameters_build, still_nr_group1, 1, develop);

static uint64_t read_gain(uint64_t key)
{
    void *task = __atomic_load_n(&owner, __ATOMIC_ACQUIRE);
    if (task && task == tx_thread_identify())
        for (unsigned int i = 0; i < 9; ++i)
            if (key == still_nr_normal_keys[i])
                return selected_gain;
    return cfg_read(key);
}
FM_HOOK_CALL(still_nr_group1, cfg_read, 13, read_gain);
