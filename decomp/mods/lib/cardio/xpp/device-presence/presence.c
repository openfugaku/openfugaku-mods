/* The device context's +0x114: -1 while no SD card is selected. */
#include "../include/fm_cardio_xpp_state.h"

int FM_CardioXpp_selected(void)
{
    const volatile int *device = READ(storage_context_slot);
    return device != 0 && device[0x114 / 4] != -1;
}
