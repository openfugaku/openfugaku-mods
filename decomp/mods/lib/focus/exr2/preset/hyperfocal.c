/* HYPERFOCAL: the snap target follows the live program aperture
 * (lib/hyperfocal). */
#include "snap_stock.h"
#include "../../include/fm_focus_preset.h"
#include "fm_hyperfocal_x70.h"

#define INFINITY_PULSES FM_HYPERFOCAL_INFINITY_PULSES

int FM_FocusPreset_hyperfocalTarget(int *target)
{
    *target = FM_hyperfocalPulses((unsigned int)READ(snap_coc_um));
    return 1;
}

/* "H 2.2m": the focus distance of a hyperfocal target, to 0.1 m below 10 m. */
static const char *hyperfocal_text(int target, char *out)
{
    int span = target - INFINITY_PULSES;
    unsigned int decimeters;
    char *p = out;

    *p++ = 'H';
    *p++ = ' ';
    if (span <= 0) {
        *p++ = 'I'; *p++ = 'N'; *p++ = 'F';
    } else {
        /* u = 18.5 + 91381.75 / span mm. */
        decimeters = (685 + 913818 / (unsigned int)span) / 1000;
        if (decimeters >= 1000)
            decimeters = 999;
        if (decimeters >= 100) {             /* whole meters, 10..99 */
            *p++ = (char)('0' + decimeters / 100);
            *p++ = (char)('0' + decimeters / 10 % 10);
        } else {
            *p++ = (char)('0' + decimeters / 10);
            *p++ = '.';
            *p++ = (char)('0' + decimeters % 10);
        }
        *p++ = 'm';
    }
    *p = 0;
    return out;
}

int FM_FocusPreset_hasTargetText(void) { return snap_distance_count != 0; }

const char *FM_FocusPreset_targetText(int target, int hyperfocal, char *out)
{
    if (hyperfocal)
        return hyperfocal_text(target, out);
    return snap_nearest_label(target)->text;
}
