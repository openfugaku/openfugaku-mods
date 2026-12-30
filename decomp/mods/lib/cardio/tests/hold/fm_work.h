#ifndef HOLD_TEST_WORK_H
#define HOLD_TEST_WORK_H
/* The test runs the scheduled work itself. */
typedef struct { int unused; } FM_Work;
#define FM_PHASE_MAIN 0
#define FM_WORK_DEFINE(name, fn, phase) static const FM_Work name = {0}
int FM_Work_schedule(const FM_Work *work);
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms);
#endif
