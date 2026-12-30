/* draw.c on AArch64 bodies: the shared source. One thing differs: where the
 * OpenGL ES calls are declared. api.h there is the firmware's ledger, which
 * names no graphics routine, so the calls come from the by-name dispatch
 * (lib/gpu, fm_gles.h) with the same names and arguments. */
#include "fm_gles.h"
#include "../../draw.c"
