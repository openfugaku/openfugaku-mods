/* Host stand-ins for what diagnostics.c includes: its timer is started by the check, its file is only counted. */
#ifndef TEST_DIAG_X70MOD_H
#define TEST_DIAG_X70MOD_H

#define X70_SHARED
#define FM_ON(event, function) void (*const test_##event)(void) = (function)

enum { X70_TIMER_PERIODIC = 1 };
struct x70_timer { int unused; };
int x70_timer_start(struct x70_timer *timer, unsigned int id, unsigned int ms, void (*callback)(void));

typedef unsigned int FM_CardioMedium;
struct FM_CardioJob { int unused; };
int FM_Cardio_ready(void);
FM_CardioMedium FM_CardioCurrentMedium(void);
int FM_Cardio_write(struct FM_CardioJob *job, FM_CardioMedium medium, const char *folder, const char *name, const char *text, int bytes);

#endif
