/* Decisions of the X-Processor 5 recording drive. Pure; host tested (tests/check.c). */
#ifndef FM_RECORDING_DRIVE_XP5_RULES_H
#define FM_RECORDING_DRIVE_XP5_RULES_H
#include <stdbool.h>
#include <stdint.h>

/* Stock USB mass-storage driver state (usbh_msc_drive_state). */
enum { FM_RecordingDriveXp5_NO_MEDIUM = 1, FM_RecordingDriveXp5_MEDIUM = 2 };

/* The generic timer of the X-M5 runs at 9.811 MHz while CNTFRQ_EL0 reads 0. */
enum { FM_RecordingDriveXp5_TIMER_HZ = 9811000 };

/* PORTSC of the USB 3 port. */
enum {
    FM_RecordingDriveXp5_CONNECTED = 0x001,  /* CCS */
    FM_RecordingDriveXp5_RESETTING = 0x010,  /* PR */
    FM_RecordingDriveXp5_POWERED = 0x200,    /* PP */
};
/* WPR | PP: warm reset, no write-one-to-clear bit set, PED 0. */
#define FM_RecordingDriveXp5_WARM_RESET 0x80000200u
static inline unsigned int FM_RecordingDriveXp5_linkState(uint32_t portsc) { return (portsc >> 5) & 0xf; }

/* Link recovery of the USB 3 port: warm resets while the host driver runs without a medium. */
struct FM_RecordingDriveXp5_Recovery {
    uint64_t tries;          /* resets since the medium was last up */
    uint64_t last;           /* time of the last reset, 0 for none */
    uint64_t polling_since;  /* start of the current Polling (7) stretch, 0 for none */
    uint64_t first_seen;     /* first tick with the driver started and no medium */
};

/* The medium is up: forget the recovery. */
static inline void FM_RecordingDriveXp5_mediumUp(struct FM_RecordingDriveXp5_Recovery *s)
{
    s->tries = 0;
    s->last = 0;
    s->polling_since = 0;
    s->first_seen = 0;
}

/* A tick with the driver started and no medium, before the port is looked at. */
static inline void FM_RecordingDriveXp5_noMedium(struct FM_RecordingDriveXp5_Recovery *s, uint64_t now)
{
    if (!s->first_seen)
        s->first_seen = now;
}

/* portsc is the USB 3 port on such a tick. Returns true when the port gets a warm reset now, and counts it.
 * Unpowered, connected, resetting and U0..U3 ports are left alone. A port in Polling (7) for 1.5 s is reset,
 * at most once a second. SS.Disabled (4), Inactive (6) and Compliance (10) are reset every 0.5 s for 20 tries,
 * then every 1.5 s. RxDetect (5) is reset 1 s after the first tick or the last reset for 12 tries, then every
 * 2 s: after a cold boot the link can stay in RxDetect until a warm reset. hz: timer frequency. */
static inline bool FM_RecordingDriveXp5_warmReset(struct FM_RecordingDriveXp5_Recovery *s, uint32_t portsc,
                                                 uint64_t now, uint64_t hz)
{
    if (!(portsc & FM_RecordingDriveXp5_POWERED))
        return false;
    if (portsc & (FM_RecordingDriveXp5_CONNECTED | FM_RecordingDriveXp5_RESETTING)) {
        s->polling_since = 0;
        return false;
    }
    unsigned int pls = FM_RecordingDriveXp5_linkState(portsc);
    if (pls <= 3) {
        s->polling_since = 0;
        return false;
    }
    bool fire = false;
    if (pls == 7) {
        if (!s->polling_since) {
            s->polling_since = now;
            return false;
        }
        if (now - s->polling_since >= hz + (hz >> 1) && (!s->last || now - s->last >= hz))
            fire = true;
    } else {
        s->polling_since = 0;
        if (pls == 6 || pls == 10 || pls == 4) {
            uint64_t wait = s->tries < 20 ? hz >> 1 : hz + (hz >> 1);
            if (!s->last || now - s->last >= wait)
                fire = true;
        } else if (pls == 5) {
            uint64_t since = s->last ? s->last : s->first_seen;
            if (now - since >= (s->tries < 12 ? hz : hz << 1))
                fire = true;
        }
    }
    if (fire) {
        s->tries++;
        s->last = now;
        s->polling_since = 0;
    }
    return fire;
}

/* PORTSC of the USB 3 port says a disk is attached or being recovered: connected or resetting, or powered in a
 * link state the recovery resets (SS.Disabled 4, Inactive 6, Polling 7, Compliance 10). RxDetect: nothing. */
static inline bool FM_RecordingDriveXp5_portBusy(uint32_t portsc)
{
    if (portsc & (FM_RecordingDriveXp5_CONNECTED | FM_RecordingDriveXp5_RESETTING))
        return true;
    unsigned int pls = FM_RecordingDriveXp5_linkState(portsc);
    return (portsc & FM_RecordingDriveXp5_POWERED) && (pls == 4 || pls == 6 || pls == 7 || pls == 10);
}

/* State of drive 0 in the stock media monitor (md_monitor_slot0_state). */
enum { FM_RecordingDriveXp5_DETECTING = 1, FM_RecordingDriveXp5_MOUNTED = 2, FM_RecordingDriveXp5_REMOUNTED = 4 };

/* SD card fallback: drive A is the SD card while no disk is attached. */
struct FM_RecordingDriveXp5_Fallback {
    uint32_t on_sd;          /* first member: read by the kind thunk; 1: drive A is the SD card */
    uint64_t absent_since;   /* disk mode: start of the stretch without a disk */
    uint64_t present_since;  /* SD mode: start of the stretch with a disk */
};

enum {
    FM_RecordingDriveXp5_GRACE_S = 3,        /* no disk for this long in disk mode: change to the SD card */
    FM_RecordingDriveXp5_GRACE_LINK_S = 10,  /* ... while the USB 3 port is busy */
    FM_RecordingDriveXp5_SETTLE_MS = 2000,   /* a disk for this long in SD mode: change back */
};

/* One media monitor tick of drive 0: present is what media_state_get reported, slot the monitor's drive 0 state,
 * drive the host driver state (usbh_msc_drive_state), busy portBusy() of the USB 3 port while the driver has no
 * medium. Returns the presence the monitor sees. Only stock transitions do the work: changing the kind while the
 * monitor is detecting makes its next debounce mount the other medium, and reporting the SD card absent while it
 * is mounted makes the monitor unmount it first. Nothing changes during a recording. */
static inline uint32_t FM_RecordingDriveXp5_fallback(struct FM_RecordingDriveXp5_Fallback *f, uint32_t present,
                                                     uint32_t slot, uint32_t drive, bool recording, bool busy,
                                                     uint64_t now, uint64_t hz)
{
    if (recording) {
        f->absent_since = 0;
        f->present_since = 0;
        return present;
    }
    if (!now)
        now = 1;
    if (!(f->on_sd & 1)) {
        f->present_since = 0;
        if (drive == FM_RecordingDriveXp5_MEDIUM || slot != FM_RecordingDriveXp5_DETECTING) {
            f->absent_since = 0;
            return present;
        }
        if (!f->absent_since)
            f->absent_since = now;
        uint64_t grace = hz * (busy ? FM_RecordingDriveXp5_GRACE_LINK_S : FM_RecordingDriveXp5_GRACE_S);
        if (now - f->absent_since >= grace) {
            f->on_sd = 1;
            f->absent_since = 0;
            return 0;
        }
        return present;
    }
    f->absent_since = 0;
    if (drive != FM_RecordingDriveXp5_MEDIUM) {
        f->present_since = 0;
        return present;
    }
    if (!f->present_since)
        f->present_since = now;
    if (now - f->present_since < hz / 1000 * FM_RecordingDriveXp5_SETTLE_MS)
        return present;
    if (slot == FM_RecordingDriveXp5_DETECTING) {
        f->on_sd = 0;
        f->present_since = 0;
        return 0;
    }
    if (slot == FM_RecordingDriveXp5_MOUNTED || slot == FM_RecordingDriveXp5_REMOUNTED)
        return 0;
    return present;
}

#endif
