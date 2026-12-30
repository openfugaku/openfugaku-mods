#include "fm_poll.h"

#include <assert.h>
#include <pthread.h>
#include <string.h>

static unsigned int now = 1000, delay, pending, checks, calls;
static int ready, schedule_error;
static enum FM_PollResult result;
static struct x70_lifetime_drain *registered;
static pthread_mutex_t platform_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t work_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t gate_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gate_cond = PTHREAD_COND_INITIALIZER;
static int gate_enabled, predicate_entered, release_predicate;

static unsigned int enter(void)
{
    pthread_mutex_lock(&platform_lock);
    return 0;
}

static void leave(unsigned int token)
{
    (void)token;
    pthread_mutex_unlock(&platform_lock);
}

unsigned int FM_Critical_localEnter(void) { return enter(); }
void FM_Critical_localLeave(unsigned int token) { leave(token); }
unsigned int FM_Critical_lock(FM_CriticalLock *lock) { (void)lock; return enter(); }
void FM_Critical_unlock(FM_CriticalLock *lock, unsigned int token) { (void)lock; leave(token); }

unsigned int FM_TimerClock_milliseconds(void) { return now; }
int x70_lifetime_stopping(void) { return 0; }
int x70_lifetime_drain_register(struct x70_lifetime_drain *drain) { registered = drain; return 0; }
int FM_Work_prepare(void) { return 1; }

int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms)
{
    int status;
    pthread_mutex_lock(&work_lock);
    (void)work;
    delay = ms;
    pending = 1;
    status = schedule_error;
    pthread_mutex_unlock(&work_lock);
    return status;
}

void FM_Work_cancel(const FM_Work *work)
{
    pthread_mutex_lock(&work_lock);
    (void)work;
    pending = 0;
    pthread_mutex_unlock(&work_lock);
}

void x70_callback_issued(void) {}
void x70_callback_returned(void) {}

FM_POLL_DEFINE(test_poll, FM_PHASE_STARTUP);
static int predicate(void)
{
    ++checks;
    pthread_mutex_lock(&gate_lock);
    if (gate_enabled) {
        predicate_entered = 1;
        pthread_cond_broadcast(&gate_cond);
        while (!release_predicate) pthread_cond_wait(&gate_cond, &gate_lock);
    }
    pthread_mutex_unlock(&gate_lock);
    return ready;
}
static void done(enum FM_PollResult r) { ++calls; result = r; }
static void tick(unsigned int ms)
{
    assert(pending);
    pending = 0;
    now += ms;
    test_poll.work->run();
}
static void *run_poll(void *unused)
{
    (void)unused;
    test_poll.work->run();
    return NULL;
}

static void test_race(int reschedule)
{
    pthread_t thread;
    gate_enabled = 1;
    ready = !reschedule;
    assert(FM_Poll_start(&test_poll, predicate, 10, 100, done) == 0);
    now += 10;
    assert(!pthread_create(&thread, NULL, run_poll, NULL));
    pthread_mutex_lock(&gate_lock);
    while (!predicate_entered) pthread_cond_wait(&gate_cond, &gate_lock);
    pthread_mutex_unlock(&gate_lock);
    assert(FM_Poll_start(&test_poll, predicate, 10, 100, done) == -16);
    FM_Poll_cancel(&test_poll);
    assert(calls == 1 && result == FM_POLL_CANCELED);
    assert(FM_Poll_start(&test_poll, predicate, 20, 100, done) == 0);
    assert(delay == 20);
    pthread_mutex_lock(&gate_lock);
    release_predicate = 1;
    pthread_cond_broadcast(&gate_cond);
    pthread_mutex_unlock(&gate_lock);
    assert(!pthread_join(thread, NULL));
    assert(calls == 1); /* the old run cannot complete the new poll */
    assert(pending && delay == 20); /* or replace its schedule */
    test_poll.work->run(); /* a fetched callback before the first check */
    assert(calls == 1 && pending && delay == 20);
    FM_Poll_cancel(&test_poll);
    assert(calls == 2 && result == FM_POLL_CANCELED);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    fm_poll_init_test_poll();
    assert(FM_Poll_start(&test_poll, predicate, 9, 100, done) == -22);
    assert(FM_Poll_start(&test_poll, predicate, 10, 60001, done) == -22);
    if (!strcmp(argv[1], "race")) { test_race(0); return 0; }
    if (!strcmp(argv[1], "race-reschedule")) { test_race(1); return 0; }
    if (!strcmp(argv[1], "failure")) {
        schedule_error = -5;
        assert(FM_Poll_start(&test_poll, predicate, 10, 100, done) == -5);
        assert(!pending && calls == 1 && result == FM_POLL_CANCELED);
        return 0;
    }
    assert(FM_Poll_start(&test_poll, predicate, 10, 25, done) == 0);
    assert(delay == 10 && !checks);
    assert(FM_Poll_start(&test_poll, predicate, 10, 25, done) == -16);
    if (!strcmp(argv[1], "done")) {
        tick(10); assert(checks == 1 && !calls && delay == 10);
        ready = 1; tick(10); assert(calls == 1 && result == FM_POLL_DONE);
    } else if (!strcmp(argv[1], "deadline")) {
        tick(10); tick(10); assert(delay == 5); tick(5);
        assert(checks == 2 && calls == 1 && result == FM_POLL_TIMED_OUT);
    } else if (!strcmp(argv[1], "cancel")) {
        FM_Poll_cancel(&test_poll); FM_Poll_cancel(&test_poll);
        assert(calls == 1 && result == FM_POLL_CANCELED && !pending);
    } else if (!strcmp(argv[1], "teardown")) {
        assert(registered && !registered->drain(registered->context));
        assert(!registered->drain(registered->context));
        assert(calls == 1 && result == FM_POLL_CANCELED && !pending);
    } else assert(0);
    FM_Poll_cancel(&test_poll);
    assert(calls == 1);
    assert(FM_Poll_start(&test_poll, predicate, 10, 25, done) == 0);
    FM_Poll_cancel(&test_poll);
    assert(calls == 2 && result == FM_POLL_CANCELED);
    return 0;
}
