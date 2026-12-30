/* The catalog's action provider registers when the camera starts: the
 * enrollments it serves are made at any later point of the boot. */
#include "fm_event.h"
#include "x70_qfn.h"

FM_ON(FM_BootSettings, x70_qfn_catalog_boot);
