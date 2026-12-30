#ifndef FM_STILL_ROW_PROBE_H
#define FM_STILL_ROW_PROBE_H

/* The records let the build check what core 1 runs. */
#include "fm_event.h"
#include "../../../../../include/fm_mod_declarations.h"
#define FM_STILL_ROW_PROBE(function) \
    FM_CORE1_CODE(function); \
    FM_CORE1_DISPATCH(function); \
    static void fm_still_probe_rows(void) { FM_StillProbeRows(function); } \
    FM_ON(FM_BootSettings, fm_still_probe_rows)

#endif
