#include "fm_cardio_job_engine.h"

#include <assert.h>
#include <limits.h>

static void check_transition(enum FM_CardioBankEvent event, int before, int after)
{
    const struct FM_CardioBankChange transition = FM_CardioBankTransition(event);
    assert(transition.before == before && transition.after == after);
}

static void bank_lifecycle(void)
{
    check_transition(FM_CARDIO_BANK_CLAIM, FM_CARDIO_BANK_LIVE, FM_CARDIO_BANK_RUNNING);
    check_transition(FM_CARDIO_BANK_CONTINUE, FM_CARDIO_BANK_RUNNING, FM_CARDIO_BANK_LIVE);
    check_transition(FM_CARDIO_BANK_RETIRE, FM_CARDIO_BANK_LIVE, FM_CARDIO_BANK_ORPHAN);
    check_transition(FM_CARDIO_BANK_REAP, FM_CARDIO_BANK_ORPHAN, FM_CARDIO_BANK_FREE);
    check_transition(FM_CARDIO_BANK_RESERVE_LATE_CLOSE, FM_CARDIO_BANK_FREE, FM_CARDIO_BANK_ORPHAN);
    check_transition(FM_CARDIO_BANK_PARK, FM_CARDIO_BANK_RUNNING, FM_CARDIO_BANK_PARKED);
    check_transition(FM_CARDIO_BANK_RESUME, FM_CARDIO_BANK_PARKED, FM_CARDIO_BANK_LIVE);
    assert(!FM_CardioBankOwnsJob(FM_CARDIO_BANK_PARKED));
    assert(!FM_CardioBankIsWatched(FM_CARDIO_BANK_PARKED));

    assert(!FM_CardioBankOwnsJob(FM_CARDIO_BANK_FREE));
    assert(FM_CardioBankOwnsJob(FM_CARDIO_BANK_LIVE));
    assert(FM_CardioBankOwnsJob(FM_CARDIO_BANK_RUNNING));
    assert(!FM_CardioBankOwnsJob(FM_CARDIO_BANK_ORPHAN));
    assert(!FM_CardioBankIsWatched(FM_CARDIO_BANK_FREE));
    assert(FM_CardioBankIsWatched(FM_CARDIO_BANK_LIVE));
    assert(!FM_CardioBankIsWatched(FM_CARDIO_BANK_RUNNING));
    assert(FM_CardioBankIsWatched(FM_CARDIO_BANK_ORPHAN));
}

static void rotate_banks(void)
{
    volatile int banks[FM_CARDIO_BANK_COUNT] = {
        FM_CARDIO_BANK_FREE, FM_CARDIO_BANK_ORPHAN, FM_CARDIO_BANK_LIVE, FM_CARDIO_BANK_FREE,
    };
    volatile unsigned int generation = 0;
    assert(FM_CardioBankAvailable(banks, &generation) == 3);
    generation = 2;
    assert(FM_CardioBankAvailable(banks, &generation) == 3);
    generation = 3;
    assert(FM_CardioBankAvailable(banks, &generation) == 0);
    generation = UINT_MAX;
    assert(FM_CardioBankAvailable(banks, &generation) == 0);

    banks[0] = FM_CARDIO_BANK_RUNNING;
    banks[3] = FM_CARDIO_BANK_ORPHAN;
    assert(FM_CardioBankAvailable(banks, &generation) == -1);
}

static void deferred_body(int bank, int a, int b)
{
    (void)bank;
    (void)a;
    (void)b;
    assert(false);
}

static void deferred_queue(void)
{
    FM_CardioDeferredBody volatile pending[FM_CARDIO_DEFERRED_OVERFLOW] = {
        deferred_body, 0, deferred_body, 0,
    };
    volatile int owners[FM_CARDIO_DEFERRED_OVERFLOW] = {2, 0, 3, 0};
    assert(FM_CardioDeferredWaiting(deferred_body, pending, owners, 0));
    assert(!FM_CardioDeferredWaiting(0, pending, owners, 0));
    assert(FM_CardioDeferredWaiting(0, pending, owners, 2));
    assert(FM_CardioDeferredWaiting(0, pending, owners, 3));

    /* A CLAIMED slot (a defer between claim and body store) is occupied:
     * it counts as waiting for the primary, and for any overflow owner,
     * whose bank field the claimer has not written yet. */
    {
        FM_CardioDeferredBody volatile claimed[FM_CARDIO_DEFERRED_OVERFLOW] = {
            0, FM_CARDIO_DEFERRED_CLAIMED, 0, 0,
        };
        volatile int strangers[FM_CARDIO_DEFERRED_OVERFLOW] = {9, 9, 9, 9};
        assert(FM_CardioDeferredWaiting(FM_CARDIO_DEFERRED_CLAIMED, pending, owners, 0));
        assert(FM_CardioDeferredWaiting(0, claimed, strangers, 3));
    }

    /* Primary free: claimed first, even with every overflow occupied. */
    {
        volatile FM_CardioDeferredBody primary = 0;
        FM_CardioDeferredBody volatile full[FM_CARDIO_DEFERRED_OVERFLOW] = {
            deferred_body, deferred_body, deferred_body, deferred_body,
        };
        assert(FM_CardioDeferredClaim(&primary, full) == FM_CARDIO_DEFERRED_PRIMARY);
        assert(primary == FM_CARDIO_DEFERRED_CLAIMED);
        /* Primary claimed: the next claim takes the first free overflow. */
        assert(FM_CardioDeferredClaim(&primary, pending) == 1);
        assert(pending[1] == FM_CARDIO_DEFERRED_CLAIMED);
        assert(FM_CardioDeferredClaim(&primary, pending) == 3);
        assert(pending[3] == FM_CARDIO_DEFERRED_CLAIMED);
        /* All full: refused, and nothing changes. */
        assert(FM_CardioDeferredClaim(&primary, pending) == FM_CARDIO_DEFERRED_FULL);
        assert(primary == FM_CARDIO_DEFERRED_CLAIMED);
        assert(pending[0] == deferred_body && pending[2] == deferred_body);
    }

    /* A CLAIMED overflow slot is skipped, never re-claimed. */
    {
        volatile FM_CardioDeferredBody primary = deferred_body;
        FM_CardioDeferredBody volatile busy[FM_CARDIO_DEFERRED_OVERFLOW] = {
            FM_CARDIO_DEFERRED_CLAIMED, deferred_body, 0, 0,
        };
        assert(FM_CardioDeferredClaim(&primary, busy) == 2);
        assert(busy[2] == FM_CARDIO_DEFERRED_CLAIMED);
        busy[3] = deferred_body;
        assert(FM_CardioDeferredClaim(&primary, busy) == FM_CARDIO_DEFERRED_FULL);
    }
}

static void watchdog_decisions(void)
{
    const unsigned int durations[] = {
        FM_CARDIO_JOB_TIMEOUT_MS, FM_CARDIO_HOLD_TIMEOUT_MS, FM_CARDIO_ORPHAN_TIMEOUT_MS,
    };
    for (unsigned int i = 0; i < sizeof durations / sizeof durations[0]; ++i) {
        const unsigned int since = UINT_MAX - 200u;
        assert(!FM_CardioDeadlineReached(since + durations[i] - 1, since, durations[i]));
        assert(FM_CardioDeadlineReached(since + durations[i], since, durations[i]));
    }

    assert(FM_CardioLostRequestAction(FM_CARDIO_REQUEST_TRANSFER, true, true, false) ==
           FM_CARDIO_LOST_QUARANTINE);
    assert(FM_CardioLostRequestAction(FM_CARDIO_REQUEST_TRANSFER, false, true, true) ==
           FM_CARDIO_LOST_QUARANTINE);
    assert(FM_CardioLostRequestAction(FM_CARDIO_REQUEST_CLOSE, true, false, true) ==
           FM_CARDIO_LOST_FINISH_READ);
    assert(FM_CardioLostRequestAction(FM_CARDIO_REQUEST_OPEN, true, false, false) ==
           FM_CARDIO_LOST_TRY_RESTART);
    assert(FM_CardioLostRequestAction(FM_CARDIO_REQUEST_OPEN, true, false, true) ==
           FM_CARDIO_LOST_EXPIRE);
    assert(FM_CardioLostRequestAction(FM_CARDIO_REQUEST_CLOSE, false, false, false) ==
           FM_CARDIO_LOST_EXPIRE);
}

static void token_bookkeeping(void)
{
    volatile int tokens[2] = {0};
    volatile unsigned int count = 0;
    FM_CardioRememberToken(tokens, &count, 2, 0);
    assert(count == 0 && FM_CardioTokenIndex(tokens, count, 0) == -1);
    FM_CardioRememberToken(tokens, &count, 2, 12);
    FM_CardioRememberToken(tokens, &count, 2, 23);
    FM_CardioRememberToken(tokens, &count, 2, 34);
    assert(count == 2 && FM_CardioTokenIndex(tokens, count, 34) == -1);
    FM_CardioForgetToken(tokens, &count, 12);
    assert(count == 1 && FM_CardioTokenIndex(tokens, count, 12) == -1);
    assert(FM_CardioTokenIndex(tokens, count, 23) == 0);
    FM_CardioForgetToken(tokens, &count, 12);
    assert(count == 1);
    FM_CardioForgetToken(tokens, &count, 23);
    assert(count == 0);
}

static void request_parameters(void)
{
    char name[4], path[64];
    assert(FM_CardioCopyName(name, sizeof name, "abc") && !strcmp(name, "abc"));
    assert(!FM_CardioCopyName(name, sizeof name, "abcd") && !strcmp(name, "abc"));
    assert(FM_CardioFolderLevels("A\\B\\C") == 3);
    FM_CardioJobPath(path, "A\\B\\C", "D", 2, 0);
    assert(!strcmp(path, "C:\\A\\B"));
    FM_CardioJobPath(path, "A\\B\\C", "D", 0, 1);
    assert(!strcmp(path, "C:\\A\\B\\C\\D"));
    FM_CardioJobPath(path, "", "D", 0, 1);
    assert(!strcmp(path, "C:\\D"));
    assert(FM_CardioReadLength(-1, 10) == 0);
    assert(FM_CardioReadLength(10, 10) == 10);
    assert(FM_CardioReadLength(11, 10) == 0);
}

static unsigned int list_time(const char *text)
{
    unsigned char value[20];
    memset(value, 0, sizeof value);
    memcpy(value, text, strlen(text) < sizeof value ? strlen(text) : sizeof value);
    return FM_CardioListTime(value);
}

static void list_times(void)
{
    static const char *const malformed[] = {
        "2021.09.01 00:00:",         /* truncated: no second */
        "1979.12.31 23:59:59", "2100.01.01 00:00:00", "0000.00.00 00:00:00",
        "2021.13.01 00:00:00", "2021.00.01 00:00:00",
        "2021.02.30 00:00:00", "2023.02.29 00:00:00", "2021.04.31 00:00:00",
        "2021.09.00 00:00:00", "2021.09.32 00:00:00",
        "2021.09.01 24:00:00", "2021.09.01 00:60:00", "2021.09.01 00:00:60",
    };
    char text[21];
    unsigned i;
    assert(list_time("2000.01.01 00:00:00") == 946684800u);
    assert(list_time("2024.02.29 12:00:00") == 1709208000u);
    assert(list_time("2021.09.01 00:00:00") == 1630454400u);
    assert(list_time("2099.12.31 23:59:59") == 4102444799u);
    assert(list_time("1980.01.01 00:00:00") == 315532800u);
    assert(list_time("2000.02.29 06:07:08") == 951804428u);
    for (i = 0; i < sizeof malformed / sizeof malformed[0]; ++i)
        assert(list_time(malformed[i]) == 0);
    /* Every one of the 20 positions is fixed: a wrong byte there is refused. */
    for (i = 0; i < 20; ++i) {
        memcpy(text, "2021.09.01 00:00:00", 20);
        text[i] = 'X';
        assert(list_time(text) == 0);
    }
    /* The NUL after the last digit is required. */
    memcpy(text, "2021.09.01 00:00:00", 20);
    text[19] = '0';
    text[20] = 0;
    assert(list_time(text) == 0);
}

int main(void)
{
    bank_lifecycle();
    rotate_banks();
    deferred_queue();
    watchdog_decisions();
    token_bookkeeping();
    request_parameters();
    list_times();
    return 0;
}

