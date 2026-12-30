/* The USB connection to a computer: what the camera's USB RAW CONV./BACKUP RESTORE mode accepts.
 *
 * A body's provider changes stock's connect step with a build-time hook. The build fails for a
 * body where that step is not located; a body with no provider keeps stock's connection. */
#ifndef FM_PC_CONNECTION_H
#define FM_PC_CONNECTION_H

#include <stdbool.h>

/* True when that mode accepts tethered shooting (control, live view and capture) from the
 * computer. Stock accepts only RAW conversion and backup there. */
bool FM_PcConnection_rawModeTethers(void);

#endif
