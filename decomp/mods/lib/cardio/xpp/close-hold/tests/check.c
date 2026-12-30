/* The wait before stock's unmount: none without a write, to the end of a write, at most a second. */
#include <assert.h>
#include "../close_hold.c"

struct FM_CardioJob *volatile FM_cardioActive;
static struct FM_CardioJob job;
static int now, ends_at, next_at, unmounts, unmounted_slot;

int dispatch_elapsed_milliseconds(int start) { assert(start == 0); return now; }

int dispatch_delay_request(int milliseconds)
{
    assert(milliseconds > 0 && milliseconds <= 50 && !FM_CardioXpp_closing());
    now += milliseconds;
    if (ends_at && now >= ends_at) {
        job.state = FM_CARDIO_FAILED;           /* an ended job, saved or not, before it leaves the queue */
        ends_at = 0;
        if (next_at) { job.state = FM_CARDIO_BUSY; ends_at = next_at; next_at = 0; }
    }
    return 0;
}

void sd_monitor_unmount(int slot)
{
    assert(FM_CardioXpp_closing());             /* no write begins from the last look on */
    unmounts++;
    unmounted_slot = slot;
}

/* How long a power-off waited with a job of `op` that ends after `end` ms (0: never). */
static int waited(int op, int state, int end)
{
    const int since = now, before = unmounts;
    job.op = op;
    job.state = state;
    ends_at = end ? now + end : 0;
    FM_cardioActive = op ? &job : 0;
    hold_unmount(0);
    assert(unmounts == before + 1 && unmounted_slot == 0 && !FM_CardioXpp_closing());
    return now - since;
}

int main(void)
{
    now = 5000;
    assert(waited(0, 0, 0) == 0);
    assert(waited(FM_CARDIO_READ, FM_CARDIO_BUSY, 0) == 0);
    assert(waited(FM_CARDIO_LIST, FM_CARDIO_BUSY, 0) == 0);
    assert(waited(FM_CARDIO_WRITE, FM_CARDIO_DONE, 0) == 0);
    const int writes[] = {FM_CARDIO_WRITE, FM_CARDIO_WRITE_AT, FM_CARDIO_STREAM_WRITE};
    for (int i = 0; i < 3; i++) {
        const int wait = waited(writes[i], FM_CARDIO_BUSY, 95);
        assert(wait >= 95 && wait < 150);
        const int limit = waited(writes[i], FM_CARDIO_BUSY, 0);
        assert(limit >= 1000 && limit < 1100);
    }
    now = -500;                                 /* the clock wraps inside the wait */
    assert(waited(FM_CARDIO_WRITE_AT, FM_CARDIO_BUSY, 0) < 1100);
    next_at = now + 300;                        /* a save of two jobs */
    assert(waited(FM_CARDIO_WRITE, FM_CARDIO_BUSY, 100) >= 300);
    return 0;
}
