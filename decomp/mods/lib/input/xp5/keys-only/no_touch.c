/* No control and no touch panel: a panel provider (../../xpp/touch) takes this
 * file's place on a body that reads its panel. */
#include "../../include/target/fm_input_provider.h"

struct FM_InputCapabilities FM_Input_providerCapabilities(void)
{
    return (struct FM_InputCapabilities){0, 0, 0, 0, 0};
}

unsigned int FM_Input_providerControlCount(void) { return 0; }

int FM_Input_providerControl(unsigned int index, struct FM_InputControl *out)
{
    (void)index;
    (void)out;
    return 0;
}

int FM_Input_providerTake(unsigned int control)
{
    (void)control;
    return 0;
}

void FM_Input_providerGive(unsigned int control) { (void)control; }

int FM_Input_providerTouchDecide(unsigned int identity, int claimed)
{
    (void)identity;
    (void)claimed;
    return 0;
}

int FM_Input_providerTouchPresent(void) { return 0; }
int FM_Input_providerTouchStockEnabled(void) { return 0; }
const struct FM_InputTouchRing *FM_Input_providerTouchRing(void) { return 0; }

/* No panel is bound: the callback is accepted and never called. */
int FM_Input_providerTouchWake(void (*wake)(void))
{
    (void)wake;
    return 0;
}

void FM_Input_providerTouchNotify(void) {}
