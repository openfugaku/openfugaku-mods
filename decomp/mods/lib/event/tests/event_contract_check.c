#include <assert.h>
#include <string.h>
#include "event_fixture.h"

unsigned int eventTrace;
int ownerLock;
const struct FM_TestShot *borrowedShot;
struct TestState observedState;
static struct TestState state;

FM_EVENT_DEFINE(FM_TestShot)
FM_NOTICE_EVENT_DEFINE(FM_TestState)
FM_NOTICE_EVENT_DEFINE(FM_TestReady)

struct TestState testState(void)
{
    return state;
}

static void lastShot(const struct FM_TestShot *shot)
{
    assert(ownerLock && shot == borrowedShot);
    eventTrace = eventTrace * 10 + 3;
}
FM_ON(FM_TestShot, lastShot);

int main(void)
{
    struct FM_TestShot shot = { 1 };
    assert(!strcmp(fm_on_FM_TestShot_lastShot.name, "lastShot"));
    borrowedShot = &shot;
    ownerLock = 1;
    FM_TestShot_emit(&shot);
    assert(eventTrace == 123);

    /* A late subscriber's query distinguishes two missed updates even
     * though the current value has returned to its original value. */
    observedState = testState();
    state = (struct TestState){ 5, 1 };
    state = (struct TestState){ 0, 2 };
    assert(observedState.value == testState().value);
    assert(observedState.revision + 2 == testState().revision);
    FM_TestState_emit();
    assert(observedState.revision == 2);
    return 0;
}
