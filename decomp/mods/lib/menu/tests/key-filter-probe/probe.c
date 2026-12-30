#include "x70_menu.h"
#include "fm_input.h"

X70_SHARED unsigned int probe_filter_order[6];
X70_SHARED unsigned int probe_filter_order_count;
X70_SHARED unsigned int probe_filter_held;
X70_SHARED unsigned int probe_filter_result[6];

static void observe_result(unsigned int code, unsigned int operation, unsigned int phase, int consumed)
{
    probe_filter_result[0] = code;
    probe_filter_result[1] = operation;
    probe_filter_result[2] = phase;
    probe_filter_result[3] = consumed;
    probe_filter_result[4] = probe_filter_held;
    ++probe_filter_result[5];
}

__attribute__((section(".text.x70mod_runtime")))
void probe_filter_observe(unsigned int enabled)
{
    FM_Input_keyFilterResultObserver = enabled ? observe_result : 0;
}

static void record(unsigned int filter, unsigned int phase)
{
    unsigned int count = READ(probe_filter_order_count);
    if (count < sizeof probe_filter_order / sizeof probe_filter_order[0]) {
        WRITE(probe_filter_order[count], (filter << 16) | phase);
        WRITE(probe_filter_order_count, count + 1);
    }
}

static int controls_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code != 5) return 0;
    record(2, phase);
    if (phase == FM_INPUT_KEY_PRESS) WRITE(probe_filter_held, 1);
    if (phase == FM_INPUT_KEY_RELEASE) WRITE(probe_filter_held, 0);
    return 1;
}

static int Focalized_filter(unsigned int code, unsigned int operation, unsigned int phase)
{
    (void)operation;
    if (code != 5) return 0;
    record(1, phase);
    /* Focalized UI lets the entry press pass, then owns release after opening. */
    return phase == FM_INPUT_KEY_RELEASE;
}

__attribute__((section(".text.x70mod_runtime")))
int probe_filter_install(void)
{
    int result = FM_Input_keyFilterRegister(controls_filter);
    return result ? result : FM_Input_keyFilterRegister(Focalized_filter);
}

__attribute__((section(".text.x70mod_runtime")))
int probe_filter_subscribe(void)
{
    return FM_Input_keyFilterResultRegister(observe_result);
}
