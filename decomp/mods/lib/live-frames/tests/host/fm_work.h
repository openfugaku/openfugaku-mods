/* Host stand-in for lib/work: one delayed item, which the test runs when it likes. */
#ifndef TEST_LIVE_FRAMES_FM_WORK_H
#define TEST_LIVE_FRAMES_FM_WORK_H

typedef struct FM_Work { void (*run)(void); } FM_Work;
#define FM_PHASE_MAIN 0
#define FM_WORK_DEFINE(name, fn, phase) static const FM_Work name = {fn}
int FM_Work_scheduleAfter(const FM_Work *work, unsigned int ms);

#endif
