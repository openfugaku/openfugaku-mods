#include "fm_capture_formats.h"
#include "shape_aspect.h"

/* Only the UI uses a row number. On the SD card the selection is a
 * proportion in the shared screen document. The preview can read the
 * custom ratio even in builds without the saved-picture selector. */
static volatile int *selection;
/* The selection belongs to the catalog. Publish the matching preset or
 * custom dimensions to the encoder, which may run on another task. */
static void publish_selection(image_aspect_ratio_t ratio)
{
    int row = shape_aspect_ratio_index(ratio, 0);
    int preset = shape_aspect_ratio_preset_at(row, 0);
    shape_aspect_ratio = ratio;
    if (preset < 0)
        FM_CaptureFormats_custom((uint16_t[]){ratio.width, ratio.height});
    if (selection)
        __atomic_store_n(selection, preset < 0 ? FM_CAPTURE_CUSTOM : preset + 1, __ATOMIC_RELEASE);
}

void FM_CaptureFormats_bindSelection(volatile int *value)
{
    selection = value;
    uint16_t pair[2];
    if (value && *value > FM_CAPTURE_OFF && *value < FM_CAPTURE_CUSTOM &&
        FM_CaptureFormats_aspect(*value, pair)) {
        image_aspect_ratio_t ratio = IMAGE_ASPECT_RATIO(pair[0], pair[1]);
        shape_aspect_ratio_enable(ratio, 1);
        publish_selection(ratio);
    }
}

int FM_CaptureFormats_select(unsigned int index)
{
    if (index >= shape_aspect_ratio_count(1)) return 0;
    publish_selection(shape_aspect_ratio_at(index, 1));
    return 1;
}

/* The section's values took effect: the catalog holds the document's custom ratios. */
static void load_selection(image_aspect_ratio_t ratio)
{
    settings_screen_t document;
    FM_Shape_screenSnapshot(&document);
    image_aspect_ratio_t custom = document.custom_aspect_ratios.n ?
        document.custom_aspect_ratios.items[0] :
        IMAGE_ASPECT_RATIO(FM_CUSTOM_WIDTH, FM_CUSTOM_HEIGHT);
    FM_CaptureFormats_custom((uint16_t[]){custom.width, custom.height});
    publish_selection(ratio);
}

static image_aspect_ratio_t stored_selection(void) { return shape_aspect_ratio; }

static image_aspect_ratio_t previous_custom(void)
{
    uint16_t pair[2];
    FM_CaptureFormats_aspect(FM_CAPTURE_CUSTOM, pair);
    image_aspect_ratio_t ratio = IMAGE_ASPECT_RATIO(pair[0], pair[1]);
    return shape_aspect_ratio_custom(ratio) ? ratio : IMAGE_ASPECT_RATIO(0, 0);
}

int FM_CaptureFormats_canEditCustom(const unsigned short pair[2])
{
    return shape_aspect_ratio_can_edit(previous_custom(), IMAGE_ASPECT_RATIO(pair[0], pair[1]));
}

int FM_CaptureFormats_editCustom(const unsigned short pair[2])
{
    image_aspect_ratio_t ratio = IMAGE_ASPECT_RATIO(pair[0], pair[1]);
    if (!shape_aspect_ratio_edit(previous_custom(), ratio)) return 0;
    shape_aspect_ratio_enable(ratio, 1);
    /* Keep the entered decimal precision while stepping through the sides.
     * The shared catalog and the SD card hold the normalized proportion. */
    publish_selection(ratio);
    return 1;
}

static void enroll(void)
{
    static const struct shape_aspect_store store = {load_selection, stored_selection};
    shape_register_aspect_store(&store);
    shape_register_feature(SHAPE_ASPECT, 0);
}
FM_ON(FM_BootSettings, enroll);
