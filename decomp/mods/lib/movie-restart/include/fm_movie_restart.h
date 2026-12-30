/* Restart the movie live view after a menu that is not the camera's own. */
#pragma once

#include "fm_event.h"

/* A choice has changed that a movie live view takes up only as it starts. Any task, as often as needed. */
void FM_MovieRestart_ask(void);

/* No menu is open. A subscriber whose choice the running view does not have sets *needed. */
struct FM_MovieRestartNeeded { int *needed; };
FM_EVENT(FM_MovieRestartNeeded, FM_EVENT_TASK, "UI task", 0, 0);
