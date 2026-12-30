/* Stock's electronic level: how often it measures the tilt and how much it smooths it.
 *
 * A body's provider changes stock's sampling with build-time hooks on the located level task.
 * The build fails for a body where the task is not located; a body with no provider keeps
 * stock's level. */
#ifndef FM_ELECTRONIC_LEVEL_H
#define FM_ELECTRONIC_LEVEL_H

#include <stdbool.h>

/* True when the level samples every 20 ms and takes the median of three samples per axis. */
bool FM_ElectronicLevel_fastSampling(void);

#endif
