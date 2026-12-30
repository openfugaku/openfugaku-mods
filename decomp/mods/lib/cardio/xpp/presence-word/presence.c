/* SD card presence on the X-T4 2.12: the stock media check (storage_media_ready) tests the word 0x14 bytes
 * after the device context slot (-1 while no SD card is mounted) instead of the device's +0x114. */
#include "../include/fm_cardio_xpp_state.h"

int FM_CardioXpp_selected(void)
{
    const volatile int *presence = (const volatile int *)((const char *)&storage_context_slot + 0x14);
    return READ(storage_context_slot) != 0 && *presence != -1;
}
