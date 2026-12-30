#ifndef FM_SETTINGS_WORK_FIXTURE_H
#define FM_SETTINGS_WORK_FIXTURE_H

#include "settings_service.h"

/* Implement these controls through the provider's scheduler and retry policy. */
void FM_WorkTestStart(struct FM_Settings *);
bool FM_WorkTestStep(void);
void FM_WorkTestPause(bool);
void FM_WorkTestRetries(unsigned int);

#endif
