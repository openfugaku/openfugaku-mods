/* The hyperfocal target on X-Processor 4: lib/hyperfocal's optics (the lens focal length and the F-number the
 * display shows) and distance, in the millimeters the saved targets use. Read only. */
#include "../../include/fm_focus_preset.h"
#include "fm_hyperfocal_xp4.h"

int FM_FocusPreset_hyperfocalTarget(int *target)
{
    struct FM_hyperfocal_optics optics;
    int coc_um = __atomic_load_n(&snap_coc_um, __ATOMIC_ACQUIRE);
    unsigned int mm;

    if (!target || coc_um <= 0 || !FM_hyperfocalReadOptics(&optics) || !FM_hyperfocalOpticsValid(&optics) ||
        !FM_hyperfocalMm(optics.focal_tenths, optics.f_number_100, coc_um, &mm)) return 0;
    *target = (int)mm;
    return 1;
}
