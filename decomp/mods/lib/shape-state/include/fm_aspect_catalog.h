#ifndef FM_ASPECT_CATALOG_H
#define FM_ASPECT_CATALOG_H

#include "../../settings/include/fm_settings_aspect.h"

#define IMAGE_ASPECT_RATIO(width_, height_) ((image_aspect_ratio_t){width_, height_})
enum {
    SHAPE_PRESET_ASPECT_RATIO_COUNT = 11,
    SHAPE_OPTIONAL_ASPECT_RATIO_COUNT = 2,
    SHAPE_CUSTOM_ASPECT_RATIO_CAPACITY = sizeof(((settings_screen_t *)0)->custom_aspect_ratios.items) /
        sizeof(((settings_screen_t *)0)->custom_aspect_ratios.items[0]),
    SHAPE_ASPECT_RATIO_CAPACITY = SHAPE_PRESET_ASPECT_RATIO_COUNT + SHAPE_CUSTOM_ASPECT_RATIO_CAPACITY
};
_Static_assert(sizeof(image_aspect_ratio_t)==4, "Ratio storage is two 16-bit dimensions");
_Static_assert(sizeof(((settings_screen_t *)0)->disabled_aspect_ratios.items)/sizeof(image_aspect_ratio_t)==
    SHAPE_ASPECT_RATIO_CAPACITY-SHAPE_OPTIONAL_ASPECT_RATIO_COUNT, "Disabled list must hold every default-on ratio");
_Static_assert(sizeof(((settings_screen_t *)0)->enabled_aspect_ratios.items)/sizeof(image_aspect_ratio_t)==
    SHAPE_OPTIONAL_ASPECT_RATIO_COUNT, "Enabled list must hold every optional preset");
int image_aspect_ratio_normalize(image_aspect_ratio_t *ratio);
int image_aspect_ratio_equal(image_aspect_ratio_t first, image_aspect_ratio_t second);
int image_aspect_ratio_valid(image_aspect_ratio_t ratio);
int image_aspect_ratio_parse(const char *text, image_aspect_ratio_t *ratio);
void image_aspect_ratio_format(image_aspect_ratio_t ratio, char *text);
/* The catalog label: ratio followed by its format name when it has one. */
#define SHAPE_ASPECT_RATIO_LABEL_SIZE 24
int shape_aspect_ratio_native(image_aspect_ratio_t ratio);
unsigned int shape_aspect_ratio_count(int enabled_only);
image_aspect_ratio_t shape_aspect_ratio_at(unsigned int index, int enabled_only);
int shape_aspect_ratio_index(image_aspect_ratio_t ratio, int enabled_only);
int shape_aspect_ratio_enabled_at(unsigned int index, int enabled_only);
int shape_aspect_ratio_preset_at(unsigned int index, int enabled_only);
void shape_aspect_ratio_label_at(unsigned int index, int enabled_only, char *text);
int shape_aspect_ratio_enabled(image_aspect_ratio_t ratio);
int shape_aspect_ratio_custom(image_aspect_ratio_t ratio);
/* Catalog edits run on the UI task. After success, the caller applies the
 * selected value through aspect-input to reconcile native state and save. */
int shape_aspect_ratio_enable(image_aspect_ratio_t ratio, int enabled);
int shape_aspect_ratio_edit(image_aspect_ratio_t previous, image_aspect_ratio_t ratio);
int shape_aspect_ratio_delete(image_aspect_ratio_t ratio);
int shape_aspect_ratio_can_edit(image_aspect_ratio_t previous, image_aspect_ratio_t ratio);

extern volatile image_aspect_ratio_t shape_aspect_ratio;
image_aspect_ratio_t shape_aspect_ratio_current(void);
image_aspect_ratio_t shape_aspect_ratio_nearest_enabled(image_aspect_ratio_t previous);
int shape_native_aspect(image_aspect_ratio_t aspect_ratio);
struct image_aspect_bounds { unsigned int left, top, width, height; };
int FM_Shape_prepareSettings(settings_screen_t *, const char *text, int length);
void FM_Shape_loadCatalog(const settings_screen_t *document);
void FM_Shape_screenSnapshot(settings_screen_t *out);
void FM_Shape_selectInDocument(settings_screen_t *document, image_aspect_ratio_t ratio);

/* The saved picture's dimensions at IMAGE SIZE `size` (0 L, 1 M, 2 S): stock's own for its
 * aspects, the encoder-aligned crop of the 3:2 size for others. */
int image_size_dimensions(int size, image_aspect_ratio_t aspect_ratio,
                          unsigned int *width, unsigned int *height);

/* Pure sensor-space geometry for the selected aspect. */
int image_aspect_bounds_for(image_aspect_ratio_t aspect_ratio, unsigned int width, unsigned int height,
                            unsigned int x_alignment, unsigned int y_alignment,
                            struct image_aspect_bounds *result);
/* The JPEG encoder's window for an added ratio inside a stock still of width x height: the
 * centered crop with the width a multiple of 16, the height a multiple of 8 and the left edge a
 * multiple of 8. 0 when the ratio is invalid or leaves the size unchanged. */
int image_aspect_encoder_window(image_aspect_ratio_t aspect_ratio, unsigned int width, unsigned int height,
                                struct image_aspect_bounds *window);

#endif
