#include <stdio.h>

#include "fm_recording_drive_xp5_rules.h"

static int failed;
static void expect(const char *what, long got, long want)
{
    if (got != want) { printf("%s: got %ld, want %ld\n", what, got, want); failed = 1; }
}

#define PORT(pls) (0x200u | (unsigned int)(pls) << 5)

static void recovery(void)
{
    const uint64_t hz = 1000;
    struct FM_RecordingDriveXp5_Recovery s = {0};
    FM_RecordingDriveXp5_noMedium(&s, 5000);
    expect("first seen", (long)s.first_seen, 5000);
    FM_RecordingDriveXp5_noMedium(&s, 6000);
    expect("first seen kept", (long)s.first_seen, 5000);
    expect("unpowered", FM_RecordingDriveXp5_warmReset(&s, 6 << 5, 9000, hz), 0);
    expect("connected", FM_RecordingDriveXp5_warmReset(&s, PORT(6) | 1, 9000, hz), 0);
    expect("resetting", FM_RecordingDriveXp5_warmReset(&s, PORT(6) | 0x10, 9000, hz), 0);
    expect("U0", FM_RecordingDriveXp5_warmReset(&s, PORT(0), 9000, hz), 0);
    expect("U3", FM_RecordingDriveXp5_warmReset(&s, PORT(3), 9000, hz), 0);
    /* Inactive: at once, then every 0.5 s */
    expect("inactive", FM_RecordingDriveXp5_warmReset(&s, PORT(6), 9000, hz), 1);
    expect("counted", (long)s.tries, 1);
    expect("inactive too soon", FM_RecordingDriveXp5_warmReset(&s, PORT(6), 9499, hz), 0);
    expect("inactive again", FM_RecordingDriveXp5_warmReset(&s, PORT(6), 9500, hz), 1);
    expect("compliance", FM_RecordingDriveXp5_warmReset(&s, PORT(10), 10000, hz), 1);
    expect("ss.disabled", FM_RecordingDriveXp5_warmReset(&s, PORT(4), 10500, hz), 1);
    /* after 20 tries the wait is 1.5 s */
    s.tries = 20;
    expect("slow after 20", FM_RecordingDriveXp5_warmReset(&s, PORT(6), 11999, hz), 0);
    expect("1.5 s after 20", FM_RecordingDriveXp5_warmReset(&s, PORT(6), 12000, hz), 1);
    /* Polling: needs 1.5 s in Polling and 1 s since the last reset */
    struct FM_RecordingDriveXp5_Recovery p = {0};
    FM_RecordingDriveXp5_noMedium(&p, 100);
    expect("polling starts", FM_RecordingDriveXp5_warmReset(&p, PORT(7), 1000, hz), 0);
    expect("polling since", (long)p.polling_since, 1000);
    expect("polling 1.4 s", FM_RecordingDriveXp5_warmReset(&p, PORT(7), 2499, hz), 0);
    expect("polling 1.5 s", FM_RecordingDriveXp5_warmReset(&p, PORT(7), 2500, hz), 1);
    expect("polling cleared by reset", (long)p.polling_since, 0);
    expect("leaving polling clears", (FM_RecordingDriveXp5_warmReset(&p, PORT(7), 2600, hz),
                                      FM_RecordingDriveXp5_warmReset(&p, PORT(0), 2700, hz), (long)p.polling_since), 0);
    /* RxDetect: 1 s after the first tick, 1 s apart for 12 tries, then 2 s */
    struct FM_RecordingDriveXp5_Recovery r = {0};
    FM_RecordingDriveXp5_noMedium(&r, 1000);
    expect("rxdetect early", FM_RecordingDriveXp5_warmReset(&r, PORT(5), 1999, hz), 0);
    expect("rxdetect 1 s", FM_RecordingDriveXp5_warmReset(&r, PORT(5), 2000, hz), 1);
    expect("rxdetect next early", FM_RecordingDriveXp5_warmReset(&r, PORT(5), 2999, hz), 0);
    expect("rxdetect next", FM_RecordingDriveXp5_warmReset(&r, PORT(5), 3000, hz), 1);
    r.tries = 12;
    expect("rxdetect slow", FM_RecordingDriveXp5_warmReset(&r, PORT(5), 4999, hz), 0);
    expect("rxdetect 2 s", FM_RecordingDriveXp5_warmReset(&r, PORT(5), 5000, hz), 1);
    expect("other link state", FM_RecordingDriveXp5_warmReset(&r, PORT(8), 99000, hz), 0);
    FM_RecordingDriveXp5_mediumUp(&r);
    expect("medium clears", (long)(r.tries | r.last | r.polling_since | r.first_seen), 0);
    expect("warm reset word", FM_RecordingDriveXp5_WARM_RESET == 0x80000200u, 1);
}

static void fallback(void)
{
    const uint64_t hz = 1000;
    enum { DETECT = FM_RecordingDriveXp5_DETECTING, MOUNT = FM_RecordingDriveXp5_MOUNTED, UP = 2, NONE = 1 };
    struct FM_RecordingDriveXp5_Fallback f = {0};
    /* disk mode, no disk: SD after 3 s, or 10 s while the port is busy */
    expect("disk mode keeps presence", FM_RecordingDriveXp5_fallback(&f, 7, DETECT, NONE, false, false, 100, hz), 7);
    expect("grace not over", FM_RecordingDriveXp5_fallback(&f, 7, DETECT, NONE, false, false, 3099, hz), 7);
    expect("busy port waits longer", FM_RecordingDriveXp5_fallback(&f, 7, DETECT, NONE, false, true, 3100, hz), 7);
    expect("to SD", FM_RecordingDriveXp5_fallback(&f, 7, DETECT, NONE, false, false, 3100, hz), 0);
    expect("on SD", (long)f.on_sd, 1);
    /* SD mode: a disk for 2 s while the SD card is mounted: report it absent; once detecting: back to the disk */
    expect("SD mode no disk", FM_RecordingDriveXp5_fallback(&f, 5, MOUNT, NONE, false, false, 4000, hz), 5);
    expect("disk settles", FM_RecordingDriveXp5_fallback(&f, 5, MOUNT, UP, false, false, 5000, hz), 5);
    expect("disk not settled", FM_RecordingDriveXp5_fallback(&f, 5, MOUNT, UP, false, false, 6999, hz), 5);
    expect("SD reported absent", FM_RecordingDriveXp5_fallback(&f, 5, MOUNT, UP, false, false, 7000, hz), 0);
    expect("remounted too", FM_RecordingDriveXp5_fallback(&f, 5, FM_RecordingDriveXp5_REMOUNTED, UP, false, false, 7100, hz), 0);
    expect("unmounting passes", FM_RecordingDriveXp5_fallback(&f, 5, 5, UP, false, false, 7200, hz), 5);
    expect("back to disk", FM_RecordingDriveXp5_fallback(&f, 5, DETECT, UP, false, false, 7300, hz), 0);
    expect("disk mode", (long)f.on_sd, 0);
    /* a disk that goes away resets the settle time */
    struct FM_RecordingDriveXp5_Fallback g = {1, 0, 0};
    FM_RecordingDriveXp5_fallback(&g, 1, DETECT, UP, false, false, 1000, hz);
    FM_RecordingDriveXp5_fallback(&g, 1, DETECT, NONE, false, false, 2000, hz);
    expect("settle restarts", FM_RecordingDriveXp5_fallback(&g, 1, DETECT, UP, false, false, 3500, hz), 1);
    /* nothing changes while recording; timers restart after it */
    struct FM_RecordingDriveXp5_Fallback r = {0};
    FM_RecordingDriveXp5_fallback(&r, 1, DETECT, NONE, false, false, 100, hz);
    expect("recording keeps", FM_RecordingDriveXp5_fallback(&r, 1, DETECT, NONE, true, false, 9000, hz), 1);
    expect("recording clears timer", (long)r.absent_since, 0);
    expect("mounted disk stays", FM_RecordingDriveXp5_fallback(&r, 1, MOUNT, NONE, false, false, 99000, hz), 1);
    expect("disk up stays", FM_RecordingDriveXp5_fallback(&r, 1, DETECT, UP, false, false, 99000, hz), 1);
    expect("time 0 counts as 1", (FM_RecordingDriveXp5_fallback(&r, 1, DETECT, NONE, false, false, 0, hz), (long)r.absent_since), 1);
    /* the port says a disk is there */
    expect("connected busy", FM_RecordingDriveXp5_portBusy(0x201), 1);
    expect("inactive busy", FM_RecordingDriveXp5_portBusy(0x200 | 6 << 5), 1);
    expect("rxdetect idle", FM_RecordingDriveXp5_portBusy(0x200 | 5 << 5), 0);
    expect("unpowered idle", FM_RecordingDriveXp5_portBusy(6 << 5), 0);
}

int main(void)
{
    recovery();
    fallback();
    return failed;
}
