#ifndef F_LOG_H
#define F_LOG_H

#include <stdbool.h>

extern volatile int f_log_enabled;
/* Recording enabled and the feature not hidden. */
bool f_log_on(void);
/* The synchronous USB entry and its UI task completion, for the camera tools:
 * the sequence it asked for has completed when both are equal. The setter
 * f_log_set_enabled answers nothing, so never install it as a USB query. */
void f_log_set_enabled(int enabled);
unsigned int f_log_request_enabled(unsigned int enabled);
extern volatile unsigned int f_log_requested, f_log_completed;
extern volatile int f_log_request_status;

#endif
