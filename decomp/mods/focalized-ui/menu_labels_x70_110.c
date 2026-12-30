/* X70 1.10: stock draws a catalog label at its record's horizontal scale
 * (ov48b_prepare_text). */
#include "target_facts.generated.h"
#include "resources.h"
#include "menu_labels.h"

/* Stock: a catalog entry's horizontal and vertical scale, in percent. */
void ov48b_resource_scales(unsigned int resource, int variant, short *scale_x, short *scale_y);

unsigned char Focalized_menuLabelWidth(uint32_t resource)
{
    short scale_x = 100, scale_y = 100;
    if (!resource || resource > FOCALIZED_ENCODING_CAPTION_LAST) return 0;
    ov48b_resource_scales(resource, 0, &scale_x, &scale_y);
    return scale_x > 0 && scale_x < 100 ? (unsigned char)scale_x : 0u;
}
