#include "boot_card_bridge.h"
#include "card_bridges.generated.h"
#include "fm_card_bridge_volume.h"
#include "kernel_timer.h"

#include <string.h>

static struct FM_CardBridge bridge;
static struct FM_CardBridgeVolume volume;
static uint32_t timer;

void FM_CardBridge_delayMicroseconds(uint32_t microseconds)
{
    FM_KernelTimer_delayMicroseconds(timer, microseconds);
}

int FM_bootCardBridge_open(const char *firmware, struct x70_fatfs_block_device *device)
{
    unsigned int index;
    int result;

    for (index = 0; index < sizeof fm_card_bridges / sizeof fm_card_bridges[0]; ++index)
        if (strcmp(firmware, fm_card_bridges[index].firmware) == 0)
            break;
    if (index == sizeof fm_card_bridges / sizeof fm_card_bridges[0])
        return FM_BootCardBridge_NONE;
    bridge.host = fm_card_bridges[index].host;
    timer = fm_card_bridges[index].timers;
    /* The bootloader leaves the timer running. */
    if (FM_KERNEL_TIMER_REG(timer, 0x8) != FM_KERNEL_TIMER_CONTROL)
        FM_KernelTimer_start(timer);
    result = FM_CardBridgeVolume_open(&volume, &bridge, device);
    return result == 0 ? FM_BootCardBridge_READY : result;
}
