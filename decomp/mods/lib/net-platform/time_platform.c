/* UTC and monotonic time for the network libraries.
 *
 * NTP writes the UTC clock through fm_nuttx_net_clock_settime(); elapsed
 * stock ticks carry that value forward.  Before the first NTP write the
 * camera calendar supplies the time.  The calendar counts seconds from 1900
 * and returns it through calendar_read_seconds(), the same conversion movie
 * metadata uses.  A calendar read can wait on stock's calendar task, so a
 * read is carried by ticks for a minute, and fm_nuttx_net_clock_cached()
 * serves callers that must not wait (the UI task).
 */
#include <errno.h>
#include <time.h>

#include "fm_nuttx_net_platform.h"

#define TICKS_PER_SECOND 100u
#define TICK_NANOSECONDS 10000000L
#define UNIX_FROM_1900 2208988800LL
#define CALENDAR_CARRY_TICKS (60u * TICKS_PER_SECOND)

extern void dispatch_get_ticks(int *ticks);
extern int calendar_read_seconds(unsigned int selector, unsigned int *seconds);

enum clock_source { CLOCK_UNKNOWN, CLOCK_CALENDAR, CLOCK_NTP };

/* The last clock read and the tick count it was read at.  The sequence is
 * odd while a writer changes the fields. */
struct clock_anchor {
    unsigned int ticks;
    long long seconds;
    long nanoseconds;
    enum clock_source source;
};
static struct clock_anchor clock_anchor;
static volatile unsigned int clock_sequence;

static unsigned int read_ticks(void)
{
    int ticks = 0;

    dispatch_get_ticks(&ticks);
    return (unsigned int)ticks;
}

static void anchor_write(enum clock_source source, long long seconds,
                         long nanoseconds)
{
    ++clock_sequence;
    __sync_synchronize();
    clock_anchor.ticks = read_ticks();
    clock_anchor.seconds = seconds;
    clock_anchor.nanoseconds = nanoseconds;
    clock_anchor.source = source;
    __sync_synchronize();
    ++clock_sequence;
}

static struct clock_anchor anchor_read(void)
{
    struct clock_anchor anchor;
    unsigned int sequence;

    do {
        while ((sequence = clock_sequence) & 1u) {
        }
        __sync_synchronize();
        anchor = clock_anchor;
        __sync_synchronize();
    } while (sequence != clock_sequence);
    return anchor;
}

/* The anchor carried forward to `ticks`. */
static void carry(const struct clock_anchor *anchor, unsigned int ticks,
                  struct timespec *time)
{
    unsigned int elapsed = ticks - anchor->ticks;
    long long seconds = anchor->seconds + elapsed / TICKS_PER_SECOND;
    long nanoseconds = anchor->nanoseconds +
                       (long)(elapsed % TICKS_PER_SECOND) * TICK_NANOSECONDS;

    while (nanoseconds >= 1000000000L) {
        nanoseconds -= 1000000000L;
        seconds++;
    }
    time->tv_sec = seconds;
    time->tv_nsec = nanoseconds;
}

int fm_nuttx_net_clock_settime(clockid_t clock_id,
                               const struct timespec *time)
{
    if (clock_id != CLOCK_REALTIME || time == NULL) {
        errno = EINVAL;
        return -1;
    }

    anchor_write(CLOCK_NTP, (long long)time->tv_sec, time->tv_nsec);
    return 0;
}

int fm_nuttx_net_clock_cached(struct timespec *time)
{
    struct clock_anchor anchor;

    if (time == NULL) {
        errno = EINVAL;
        return -1;
    }
    anchor = anchor_read();
    if (anchor.source == CLOCK_UNKNOWN) {
        errno = EAGAIN;
        return -1;
    }
    carry(&anchor, read_ticks(), time);
    return 0;
}

int clock_gettime(clockid_t clock_id, struct timespec *time)
{
    struct clock_anchor anchor;
    unsigned int ticks;
    unsigned int seconds;

    if (time == NULL) {
        errno = EINVAL;
        return -1;
    }

    ticks = read_ticks();
    if (clock_id == CLOCK_MONOTONIC) {
        time->tv_sec = ticks / TICKS_PER_SECOND;
        time->tv_nsec = (long)(ticks % TICKS_PER_SECOND) * TICK_NANOSECONDS;
        return 0;
    }
    if (clock_id != CLOCK_REALTIME) {
        errno = EINVAL;
        return -1;
    }

    anchor = anchor_read();
    if (anchor.source == CLOCK_NTP ||
        (anchor.source == CLOCK_CALENDAR &&
         ticks - anchor.ticks < CALENDAR_CARRY_TICKS)) {
        carry(&anchor, ticks, time);
        return 0;
    }
    if (calendar_read_seconds(0, &seconds) != 0) {
        if (anchor.source == CLOCK_CALENDAR) {
            carry(&anchor, ticks, time);
            return 0;
        }
        errno = EIO;
        return -1;
    }
    anchor_write(CLOCK_CALENDAR, (long long)seconds - UNIX_FROM_1900, 0);
    time->tv_sec = (long long)seconds - UNIX_FROM_1900;
    time->tv_nsec = 0;
    return 0;
}


/* Stock's time (0x01dae620) is the Wi-Fi overlay's os_get_time: outside
 * that overlay its address holds other code, so mods link this one. */
time_t time(time_t *result)
{
    struct timespec now;
    time_t seconds = clock_gettime(CLOCK_REALTIME, &now) == 0
        ? (time_t)now.tv_sec : (time_t)-1;

    if (result != NULL)
        *result = seconds;
    return seconds;
}
