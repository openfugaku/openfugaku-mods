/* Stock calls raw_conversion_init when it enters the conversion's list. The
 * call keeps the rows when force is 0 and raw_conversion_keep_settings is 1,
 * which stock sets when a preview returns to the list; otherwise it sets them
 * from the picture. */
#include <string.h>
#include "x70mod.h"
#include "fm_camera_state.h"
#include "../include/fm_raw_conversion_samples.h"
#include "../include/fm_raw_conversion_samples_list.h"

extern const char raw_conversion_init_call[];
extern const volatile unsigned char raw_conversion_keep_settings;
extern void raw_conversion_init(unsigned int force);

static FM_RawConversionSamplesListHandler current;
static char listed[48]; /* the picture the list was last entered for */

void FM_RawConversionSamples_setListHandler(FM_RawConversionSamplesListHandler handler)
{
    current = handler;
}

static void initialize(unsigned int force)
{
    if (current && FM_CameraState_mode() != FM_CAMERA_STATE_REC) {
        const char *const path = FM_RawConversionSamples_selectedPath();
        unsigned int i;
        const int opened = force || raw_conversion_keep_settings != 1 || strncmp(listed, path, sizeof listed - 1);
        for (i = 0; i < sizeof listed - 1 && path[i]; ++i) listed[i] = path[i];
        listed[i] = 0;
        current(opened);
    }
    raw_conversion_init(force);
}
FM_HOOK_BL(raw_conversion_init_call, initialize);
