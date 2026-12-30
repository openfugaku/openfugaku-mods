/* Full HD movies made from the camera's 4K readout. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Turn supersampling on or off. The camera counts it as on from power-on,
 * because the first live view starts before the settings can be read.
 *
 * byUser: the photographer changed it in the menu. It applies at once, since
 * live view restarts when the menu closes. Otherwise (a value from the saved
 * settings) the running live view keeps its readout, and the value applies
 * from the next menu, or in photo mode. Task context. */
void FM_MovieSupersampling_set(bool on, bool byUser);

/* Whether the camera's movie settings leave a choice: a Full HD frame, a frame
 * rate the 4K readout has, and no setting beside them that needs another
 * readout. For menus only: it asks stock's settings reader. */
bool FM_MovieSupersampling_isAvailable(void);
