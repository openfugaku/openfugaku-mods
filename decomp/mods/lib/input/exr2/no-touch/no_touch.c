#include "../../include/target/fm_input_provider.h"

const struct FM_InputTouchRing *FM_Input_providerTouchRing(void) { return 0; }
int FM_Input_providerTouchWake(void (*wake)(void))
{
    /* A panel-less body accepts the registration and never posts a report,
     * as lib/touch's no-panel half did: the runtime refuses to start when a
     * provider answers that it cannot take the wake callback. */
    (void)wake;
    return 0;
}
void FM_Input_providerTouchNotify(void) {}

int FM_InputExr2Touch_take(unsigned int control)
{
    (void)control;
    return 0;
}
void FM_InputExr2Touch_give(unsigned int control) { (void)control; }
int FM_InputExr2Touch_decide(unsigned int identity, int claimed)
{
    (void)identity;
    (void)claimed;
    return 0;
}
int FM_InputExr2Touch_present(void) { return 0; }
int FM_InputExr2Touch_stockEnabled(void) { return 0; }
