/* Stock's power management: the batteries as stock last read them (nothing here talks to a battery), and the
 * start of a power off. A body's wiring selects the parts its stock firmware is located for. */
#ifndef FM_POWER_H
#define FM_POWER_H

#include <stdint.h>

#include "fm_event.h"

enum FM_PowerSlot {
    FM_POWER_SLOT_BODY = 0,
    FM_POWER_SLOT_GRIP_LEFT,
    FM_POWER_SLOT_GRIP_RIGHT,
    FM_POWER_SLOTS,
};

struct FM_PowerBattery {
    uint16_t percent;       /* the percentage stock shows, 0 to 100 */
    uint16_t fullMah;       /* what the battery says it holds when full */
    uint16_t remainingMah;  /* the battery's own count of what is left */
    uint8_t healthPercent;  /* what the battery says is left of its first capacity */
    uint8_t present;
};

struct FM_PowerBatteries {
    struct FM_PowerBattery slot[FM_POWER_SLOTS];
    uint32_t ticks10ms;     /* when stock read them: a running 10 ms count; may wrap */
    uint8_t usbPower;       /* USB power present: the counts do not show use */
};

/* All values from one reading by stock. Callable from any task; never waits.
 * 0, or -11 while stock has not read the batteries since the mod started. */
int FM_Power_batteries(struct FM_PowerBatteries *out);

/* Stock has read the batteries again: FM_Power_batteries has new values. On
 * stock's battery task, about twice a second, with the camera's screen in any
 * state. */
FM_NOTICE_EVENT(FM_BatteryRefreshed, FM_EVENT_TASK, "none", 0, 0);

/* The camera is about to power off (switch OFF or AUTO POWER OFF): stock's
 * system deinit has not started, so the SD card is still mounted. Delivered on
 * the UI task. A subscriber finishes its SD card work before it returns
 * (FM_Cardio_writeNow): stock unmounts the card soon after, and work queued to
 * another task races that. The USB restart path does not pass here. */
FM_NOTICE_EVENT(FM_PowerOffStarting, FM_EVENT_TASK, "ui task", FM_EVENT_MAY_BLOCK, 0);

#endif
