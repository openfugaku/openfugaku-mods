/* Calibration-independent labels for the XPP integer-millimeter setting. */
#include "../../include/fm_focus_preset.h"
#include "fm_focus_scale_units.h"

static char *decimal(char *out, unsigned int value)
{
    char reversed[6];
    unsigned int count = 0;
    do { reversed[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) *out++ = reversed[--count];
    return out;
}

int FM_FocusPreset_hasTargetText(void) { return 1; }

const char *FM_FocusPreset_targetText(int target, int hyperfocal, char *out)
{
    char label[8], *p = label;
    unsigned int value = (unsigned int)target, index = 0;
    if (!out || target <= 0 || value > FM_FOCUS_SCALE_INFINITY) return 0;
    if (hyperfocal) { *p++ = 'H'; *p++ = ' '; }
    if (value == FM_FOCUS_SCALE_INFINITY) {
        *p++ = 'I'; *p++ = 'N'; *p++ = 'F';
    } else if (value < 100) {
        p = decimal(p, value); *p++ = 'm'; *p++ = 'm';
    } else {
        unsigned int tenths = (value + 50) / 100;
        if (tenths >= 100) p = decimal(p, (value + 500) / 1000);
        else {
            p = decimal(p, tenths / 10);
            if (tenths % 10) { *p++ = '.'; *p++ = (char)('0' + tenths % 10); }
        }
        *p++ = 'm';
    }
    *p = 0;
    do { out[index] = label[index]; } while (label[index++]);
    return out;
}
