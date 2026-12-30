#ifndef FM_CARDIO_JOB_ENGINE_H
#define FM_CARDIO_JOB_ENGINE_H

#include <stdbool.h>
#include <string.h>

/* Cardio supplies the storage and synchronizes observations and updates.
 * Inline the decisions under the caller's compiler and execution constraints. */
enum FM_CardioBankState {
    FM_CARDIO_BANK_FREE,
    FM_CARDIO_BANK_LIVE,
    FM_CARDIO_BANK_RUNNING,
    FM_CARDIO_BANK_ORPHAN,
    /* A sequential session owns its handle, with no request or DMA pending. */
    FM_CARDIO_BANK_PARKED,
};

enum FM_CardioBankEvent {
    FM_CARDIO_BANK_CLAIM,
    FM_CARDIO_BANK_CONTINUE,
    FM_CARDIO_BANK_RETIRE,
    FM_CARDIO_BANK_REAP,
    FM_CARDIO_BANK_RESERVE_LATE_CLOSE,
    FM_CARDIO_BANK_PARK,
    FM_CARDIO_BANK_RESUME,
};

struct FM_CardioBankChange {
    int before;
    int after;
};

static inline struct FM_CardioBankChange FM_CardioBankTransition(enum FM_CardioBankEvent event)
{
    switch (event) {
    case FM_CARDIO_BANK_CLAIM:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_LIVE, FM_CARDIO_BANK_RUNNING};
    case FM_CARDIO_BANK_CONTINUE:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_RUNNING, FM_CARDIO_BANK_LIVE};
    case FM_CARDIO_BANK_RETIRE:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_LIVE, FM_CARDIO_BANK_ORPHAN};
    case FM_CARDIO_BANK_REAP:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_ORPHAN, FM_CARDIO_BANK_FREE};
    case FM_CARDIO_BANK_RESERVE_LATE_CLOSE:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_FREE, FM_CARDIO_BANK_ORPHAN};
    case FM_CARDIO_BANK_PARK:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_RUNNING, FM_CARDIO_BANK_PARKED};
    case FM_CARDIO_BANK_RESUME:
        return (struct FM_CardioBankChange){FM_CARDIO_BANK_PARKED, FM_CARDIO_BANK_LIVE};
    }
    return (struct FM_CardioBankChange){-1, -1};
}

static inline bool FM_CardioBankOwnsJob(int state)
{
    return state == FM_CARDIO_BANK_LIVE || state == FM_CARDIO_BANK_RUNNING;
}

static inline bool FM_CardioBankIsWatched(int state)
{
    return state == FM_CARDIO_BANK_LIVE || state == FM_CARDIO_BANK_ORPHAN;
}

enum { FM_CARDIO_BANK_COUNT = 4 };

/* Probe from the bank after the last job. Only free banks can be reused. */
static inline int FM_CardioBankAvailable(const volatile int states[],
                                         const volatile unsigned int *generation)
{
    int step;
    for (step = 1; step <= FM_CARDIO_BANK_COUNT; ++step)
        if (states[(*generation + step) % FM_CARDIO_BANK_COUNT] == FM_CARDIO_BANK_FREE)
            return (int)((*generation + step) % FM_CARDIO_BANK_COUNT);
    return -1;
}

enum {
    FM_CARDIO_JOB_TIMEOUT_MS = 40000u,
    FM_CARDIO_HOLD_TIMEOUT_MS = 10000u,
    FM_CARDIO_ORPHAN_TIMEOUT_MS = 120000u,
};

static inline bool FM_CardioDeadlineReached(unsigned int now, unsigned int since,
                                            unsigned int interval)
{
    return now - since >= interval;
}

typedef void (*FM_CardioDeferredBody)(int bank, int a, int b);

enum {
    FM_CARDIO_DEFERRED_OVERFLOW = 4,
    FM_CARDIO_DEFERRED_PRIMARY = -1,
    FM_CARDIO_DEFERRED_FULL = -2,
};

/* Sentinel for a slot claimed by a defer that has not stored its body
 * yet: no function pointer on ARM is the odd value 1, and cardio is an
 * arm_fast_path unit. Readers treat it as occupied but not ready. */
#define FM_CARDIO_DEFERRED_CLAIMED ((FM_CardioDeferredBody)1)

/* Claim a bank's slot before its fields are written, so two concurrent
 * defers cannot pick the same slot: the per-bank primary first, then the
 * first free overflow slot, or FULL once those slots are occupied. The
 * claimer stores the real body only after the bank and arguments. */
static inline int FM_CardioDeferredClaim(volatile FM_CardioDeferredBody *primary,
    volatile FM_CardioDeferredBody overflow[])
{
    int i;
    if (__sync_bool_compare_and_swap(primary, (FM_CardioDeferredBody)0,
                                     FM_CARDIO_DEFERRED_CLAIMED))
        return FM_CARDIO_DEFERRED_PRIMARY;
    for (i = 0; i < FM_CARDIO_DEFERRED_OVERFLOW; ++i)
        if (__sync_bool_compare_and_swap(&overflow[i], (FM_CardioDeferredBody)0,
                                         FM_CARDIO_DEFERRED_CLAIMED))
            return i;
    return FM_CARDIO_DEFERRED_FULL;
}

static inline bool FM_CardioDeferredWaiting(FM_CardioDeferredBody primary,
    const volatile FM_CardioDeferredBody overflow[], const volatile int owners[], int bank)
{
    int i;
    if (primary)
        return true;
    for (i = 0; i < FM_CARDIO_DEFERRED_OVERFLOW; ++i)
        if (overflow[i] == FM_CARDIO_DEFERRED_CLAIMED ||
            (overflow[i] && owners[i] == bank))
            return true;
    return false;
}

enum FM_CardioRequestStage {
    FM_CARDIO_REQUEST_NONE,
    FM_CARDIO_REQUEST_OPEN,
    FM_CARDIO_REQUEST_TRANSFER,
    FM_CARDIO_REQUEST_CLOSE,
    FM_CARDIO_REQUEST_DELETE,
    FM_CARDIO_REQUEST_READONLY,
    FM_CARDIO_REQUEST_LOST = 0x10,
};

enum FM_CardioLostRequest {
    FM_CARDIO_LOST_QUARANTINE,
    FM_CARDIO_LOST_FINISH_READ,
    FM_CARDIO_LOST_TRY_RESTART,
    FM_CARDIO_LOST_EXPIRE,
};

static inline enum FM_CardioLostRequest FM_CardioLostRequestAction(int stage, bool reading,
                                                                 bool transfer, bool retried)
{
    if (transfer)
        return FM_CARDIO_LOST_QUARANTINE;
    if (!reading)
        return FM_CARDIO_LOST_EXPIRE;
    if (stage == FM_CARDIO_REQUEST_CLOSE)
        return FM_CARDIO_LOST_FINISH_READ;
    return retried ? FM_CARDIO_LOST_EXPIRE : FM_CARDIO_LOST_TRY_RESTART;
}

/* Pending tokens stay excluded until their callbacks retire them. */
static inline void FM_CardioRememberToken(volatile int tokens[], volatile unsigned int *count,
                                          unsigned int capacity, int token)
{
    const unsigned int n = *count;
    if (token && n < capacity) {
        tokens[n] = token;
        *count = n + 1;
    }
}

static inline int FM_CardioTokenIndex(const volatile int tokens[], unsigned int count, int token)
{
    unsigned int i;
    for (i = 0; i < count; ++i)
        if (token && tokens[i] == token)
            return (int)i;
    return -1;
}

static inline void FM_CardioForgetToken(volatile int tokens[], volatile unsigned int *count,
                                        int token)
{
    const unsigned int n = *count;
    const int index = FM_CardioTokenIndex(tokens, n, token);
    if (index >= 0) {
        tokens[index] = tokens[n - 1];
        *count = n - 1;
    }
}

static inline int FM_CardioCopyName(char *out, int size, const char *in)
{
    int i = 0;
    while (in[i] && i < size - 1) {
        out[i] = in[i];
        i++;
    }
    out[i] = 0;
    return in[i] == 0;
}

/* Days in `month` of a year that is `leap` (1) or not (0). */
static inline unsigned int FM_CardioMonthDays(unsigned int month, int leap)
{
    if (month == 2) return leap ? 29u : 28u;
    if (month == 4 || month == 6 || month == 9 || month == 11) return 30u;
    return 31u;
}

/* Stock's listing records carry a file's last-write time as the 20-byte text
 * "YYYY.MM.DD HH:MM:SS" and a NUL. Returns it as seconds from 1970-01-01 in the camera's civil
 * time (no time zone), or 0 for any other text: fixed digit and separator positions, a year in
 * 1980..2099, a month 1..12, a day that month has (leap years included), an hour 0..23 and a
 * minute and second 0..59. 32-bit arithmetic only, for the camera and the host. */
static inline unsigned int FM_CardioListTime(const unsigned char *text)
{
    unsigned int value[6] = {0, 0, 0, 0, 0, 0};
    unsigned int at = 0, year, month, day, hour, minute, second, days;
    int i, n, leap;
    for (i = 0; i < 6; ++i) {
        for (n = i == 0 ? 4 : 2; n > 0; --n) {
            const unsigned int digit = (unsigned int)text[at++] - (unsigned int)'0';
            if (digit > 9u) return 0;
            value[i] = value[i] * 10u + digit;
        }
        if (i < 5 && text[at++] != (i < 2 ? '.' : i == 2 ? ' ' : ':')) return 0;
    }
    if (text[at]) return 0;
    year = value[0];
    month = value[1];
    day = value[2];
    hour = value[3];
    minute = value[4];
    second = value[5];
    if (year < 1980u || year > 2099u || month < 1u || month > 12u ||
        hour > 23u || minute > 59u || second > 59u)
        return 0;
    leap = (year % 4u == 0u && year % 100u != 0u) || year % 400u == 0u;
    if (day < 1u || day > FM_CardioMonthDays(month, leap)) return 0;
    /* 1970..2099 has no century that is not a leap year (2000 is one and 2100 is outside the
     * range), so only the fourth-year rule counts: one leap day per year divisible by 4 after
     * 1970 and before `year`. */
    days = (year - 1970u) * 365u + (year - 1969u) / 4u;
    for (i = 1; (unsigned int)i < month; ++i) days += FM_CardioMonthDays((unsigned int)i, leap);
    days += day - 1u;
    return days * 86400u + hour * 3600u + minute * 60u + second;
}

static inline int FM_CardioFolderLevels(const char *folder)
{
    int levels = 1;
    for (; *folder; folder++)
        if (*folder == '\\')
            levels++;
    return levels;
}

/* Build a path from previously validated components. Cardio selects the
 * drive and replaces byte zero before passing the path to storage. */
static inline void FM_CardioJobPath(char *out, const char *folder, const char *name,
                                    int levels, int with_name)
{
    const char *f = folder;
    char *p = out;
    int level = 0;
    *p++ = 'C';
    *p++ = ':';
    *p++ = '\\';
    while (*f) {
        if (*f == '\\' && ++level == levels)
            break;
        *p++ = *f++;
    }
    if (with_name) {
        if (folder[0]) *p++ = '\\';
        p += strlen(strcpy(p, name));
    }
    *p = 0;
}

static inline int FM_CardioReadLength(int bytes, int limit)
{
    return bytes < 0 || bytes > limit ? 0 : bytes;
}

#endif

