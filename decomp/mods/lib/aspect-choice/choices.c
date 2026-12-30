/* What the menu offers: the catalog's enabled proportions, or, where stock's menus have no room
 * for an editable list, fixed presets. */
#include "fm_aspect_choice.h"
#include "fm_aspect_presets.h"

#if FM_ASPECT_CHOICE_MENU
#if FM_ASPECT_CHOICE_EDITABLE
_Static_assert(FM_STOCK_ASPECT_CHOICES >= SHAPE_ASPECT_RATIO_CAPACITY, "Stock's menus hold the catalog");

unsigned int FM_AspectChoice_count(void) { return shape_aspect_ratio_count(1); }
image_aspect_ratio_t FM_AspectChoice_at(unsigned int index) { return shape_aspect_ratio_at(index, 1); }
int FM_AspectChoice_preset(unsigned int index) { return shape_aspect_ratio_preset_at(index, 1); }

void FM_AspectChoice_label(unsigned int index, char text[SHAPE_ASPECT_RATIO_LABEL_SIZE])
{
#if FM_STOCK_ASPECT_NAMED
    shape_aspect_ratio_label_at(index, 1, text);
#else
    image_aspect_ratio_format(shape_aspect_ratio_at(index, 1), text);
#endif
}
#else
/* The catalog's presets without its optional ones, plus 21:9 and 1.43:1, widest first. */
static const image_aspect_ratio_t presets[] = {FM_ASPECT_XP4(FM_ASPECT_PAIR)};
/* Only the TX-1 caption fits its format name in the popup. */
#define SHORT_LABEL(w, h, label, ...) label,
#define NAMED_LABEL(w, h, label, key, name, ...) label " " name,
static const char *const labels[] = {
    FM_ASPECT_ROWS(SHORT_LABEL, NAMED_LABEL, FM_ASPECT_SKIP, SHORT_LABEL)
};
#undef NAMED_LABEL
#undef SHORT_LABEL
enum { PRESETS = sizeof presets / sizeof *presets };
_Static_assert(PRESETS <= FM_STOCK_ASPECT_CHOICES && PRESETS == sizeof labels / sizeof *labels,
               "Stock's menus hold every preset");

unsigned int FM_AspectChoice_count(void) { return PRESETS; }
image_aspect_ratio_t FM_AspectChoice_at(unsigned int index)
{
    return index < PRESETS ? presets[index] : IMAGE_ASPECT_RATIO(0, 0);
}
int FM_AspectChoice_preset(unsigned int index) { return index < PRESETS ? (int)index : -1; }

void FM_AspectChoice_label(unsigned int index, char text[SHAPE_ASPECT_RATIO_LABEL_SIZE])
{
    const char *label = index < PRESETS ? labels[index] : "";
    unsigned int at = 0;
    while (label[at] && at + 1 < SHAPE_ASPECT_RATIO_LABEL_SIZE) {
        text[at] = label[at];
        ++at;
    }
    text[at] = 0;
}
#endif
#endif
