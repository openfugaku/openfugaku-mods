#include "fm_event_host.h"
#include "fm_event.h"

struct FM_TestShot { unsigned int number; };
struct TestState { unsigned int value, revision; };
struct TestState testState(void);

FM_EVENT(FM_TestShot, FM_EVENT_TASK, "test owner lock", FM_EVENT_MAY_BLOCK, 0);
FM_STATE_EVENT(FM_TestState, FM_EVENT_TASK, "test owner lock",
               FM_EVENT_MAY_SCHEDULE, 0, testState);
FM_NOTICE_EVENT(FM_TestReady, FM_EVENT_TASK, "test owner lock",
                FM_EVENT_MAY_SCHEDULE, 0);

extern unsigned int eventTrace;
extern int ownerLock;
extern struct TestState observedState;
extern const struct FM_TestShot *borrowedShot;
