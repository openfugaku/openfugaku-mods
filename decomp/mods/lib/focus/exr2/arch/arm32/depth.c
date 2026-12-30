#include "../../../include/fm_focus.h"
#include "gen/focus_exr2_target.generated.h"

/* Stock's depth of field in lens units, as the MF distance bar spreads its
 * near and far ends around the focus: configuration_relative_scale(zoom row, iris, 100), which is
 * 2 N c over the lens's own focus sensitivity for that zoom row. The lens
 * supplies the sensitivity at attach; a lens with no scale gives none. */
/* The configuration byte that is 1 for a lens with no MF distance scale. Its key is the body's own: the first thing
 * that stock routine reads (target field lens_no_scale_key; 0x19009 on the X70 1.10, 0x3e0009 on the X-E2S 1.11). */
#define NO_SCALE_KEY FOCUS_EXR2_LENS_NO_SCALE_KEY
#define IRIS_ROW 31             /* configuration_mapped_word: entries per zoom row */
#define MIN_ENTRY 500           /* F0.5 x1000: a smaller entry is not an F-number */
#define MAX_ENTRY 64000         /* F64 */

extern int configuration_read_byte(unsigned int key);
extern unsigned int configuration_get_split_index(void);
extern unsigned short configuration_transform_mapped_word(int index, int zoom_row);
extern unsigned int configuration_relative_scale(int zoom_row, int index, int value);
extern int lens_control_get_valid_resource_index(void);

int FM_Focus_depthOfField(void)
{
    unsigned int wanted = FM_Focus_fNumber() * 10u, best = ~0u, count, index, width, entry = 0;
    int zoom_row, iris = -1;
    if (!wanted || configuration_read_byte(NO_SCALE_KEY) == 1) return 0;
    zoom_row = lens_control_get_valid_resource_index();
    count = configuration_get_split_index();
    /* The iris entry whose F-number (x1000) is nearest the displayed one. */
    for (index = 0; index < count && index < IRIS_ROW; ++index) {
        unsigned int f = configuration_transform_mapped_word((int)index, zoom_row);
        unsigned int distance = f > wanted ? f - wanted : wanted - f;
        if (distance < best) {
            best = distance;
            iris = (int)index;
            entry = f;
        }
    }
    if (iris < 0 || entry < MIN_ENTRY || entry > MAX_ENTRY) return 0;
    width = configuration_relative_scale(zoom_row, iris, 100);
    if (width >= 0xffffu) return 0;
    /* The width is linear in the entry's F-number (2 N c), and the entry
     * found need not be the displayed one: kit 111 r7 found the same entry
     * at F1.8 and F2.8 (width 54 for both). */
    return (int)((width * wanted + entry / 2u) / entry);
}
