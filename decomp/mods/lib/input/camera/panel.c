#include "x70mod.h"
#include "../include/target/fm_input_provider.h"

static X70_SHARED struct {
    volatile unsigned int head;
    struct FM_InputTouch slots[32];
} touch_ring;
static X70_SHARED void (*volatile touch_wakes[4])(void);

const struct FM_InputTouchRing *FM_Input_providerTouchRing(void)
{
    static const struct FM_InputTouchRing ring = {
        &touch_ring.head, touch_ring.slots, 32u,
    };
    return &ring;
}

int FM_Input_providerTouchWake(void (*wake)(void))
{
    unsigned int i;
    for (i = 0; i < 4; ++i)
        if (touch_wakes[i] == wake || __sync_bool_compare_and_swap(&touch_wakes[i], 0, wake))
            return 0;
    return -1;
}

void FM_Input_providerTouchNotify(void)
{
    unsigned int i;
    for (i = 0; i < 4; ++i)
        if (touch_wakes[i]) touch_wakes[i]();
}
