#include <assert.h>
#include "event_fixture.h"

static void firstShot(const struct FM_TestShot *shot)
{
    assert(ownerLock && shot == borrowedShot);
    eventTrace = eventTrace * 10 + shot->number;
    FM_TestReady_emit();
}
FM_ON(FM_TestShot, firstShot);

static void readState(void)
{
    assert(ownerLock);
    observedState = testState();
}
FM_ON(FM_TestState, readState);

static void ready(void)
{
    assert(ownerLock);
    eventTrace = eventTrace * 10 + 2;
}
FM_ON(FM_TestReady, ready);
