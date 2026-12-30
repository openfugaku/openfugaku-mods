/* Shared by the X-Processor 5 recording drive sources: the xHCI block and the generic timer. */
#ifndef RECORDING_DRIVE_XP5_H
#define RECORDING_DRIVE_XP5_H
#include <stdint.h>

#include "recording_drive_xp5_target.generated.h"
#include "fm_recording_drive_xp5_rules.h"

#define FM_RecordingDriveXp5_XHCI ((unsigned long)RECORDING_DRIVE_XP5_RECORDING_DRIVE_XHCI)

static inline uint64_t FM_RecordingDriveXp5_now(void)
{
    uint64_t now;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
    return now;
}

static inline uint64_t FM_RecordingDriveXp5_hz(void)
{
    uint64_t hz;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
    return hz ? hz : FM_RecordingDriveXp5_TIMER_HZ;
}

/* Is the address mapped for an EL1 read? */
static inline int FM_RecordingDriveXp5_mapped(unsigned long address)
{
    unsigned long par;
    __asm__ volatile("at s1e1r, %1\n isb\n mrs %0, par_el1" : "=r"(par) : "r"(address) : "memory");
    return !(par & 1);
}

/* PORTSC of port 2, the USB 3 port of the protocol capabilities, or 0 while the xHCI block is not mapped or
 * its CAPLENGTH is implausible. */
static inline volatile uint32_t *FM_RecordingDriveXp5_usb3Port(void)
{
    const unsigned long xhci = FM_RecordingDriveXp5_XHCI;
    if (!FM_RecordingDriveXp5_mapped(xhci))
        return 0;
    unsigned int length = *(volatile uint32_t *)xhci & 0xff;
    if (length < 0x20 || length > 0x80)
        return 0;
    return (volatile uint32_t *)(xhci + length + 0x410);
}

#endif
