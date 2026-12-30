/* The selection, and the camera set for it. */
#include "fm_aspect_choice.h"

#if FM_ASPECT_CHOICE_MENU
#include "fm_event.h"
#include "fm_focus_frame_window.h"
#include "x70_settings.h"
#if FM_STOCK_ASPECT_LISTED
#include "fm_capture_formats.h"
#endif
#if FM_STOCK_ASPECT_MOVES_SAVED
#include "fm_picture_aspect.h"
#include "fm_tasks.h"
#endif

static void save(void) { FM_NativeSettingsRequestSave(&shape_settings, 0); }

static int place_of(image_aspect_ratio_t ratio)
{
    unsigned int index;
    for (index = 0; index < FM_AspectChoice_count(); ++index)
        if (image_aspect_ratio_equal(FM_AspectChoice_at(index), ratio)) return (int)index;
    return -1;
}

image_aspect_ratio_t FM_AspectChoice_current(void)
{
#if FM_STOCK_ASPECT_LISTED
    uint16_t applied[2];
    FM_StockPictureAspect_applied(applied);
    return IMAGE_ASPECT_RATIO(applied[0], applied[1]);
#else
    return shape_aspect_ratio_current();
#endif
}

int FM_AspectChoice_currentIndex(void)
{
    const image_aspect_ratio_t current = FM_AspectChoice_current();
    const int index = place_of(current);
#if defined(A7_CARD_TARGET)
    /* Stock's chooser opens on a row, so a proportion set apart from the list shows its nearest. */
    if (index < 0) return place_of(shape_aspect_ratio_nearest_enabled(current));
#endif
    return index;
}

bool FM_AspectChoice_offered(void) { return FM_StockPictureAspect_offered(); }

bool FM_AspectChoice_available(image_aspect_ratio_t ratio)
{
    return image_aspect_ratio_valid(ratio) && place_of(ratio) >= 0 &&
        FM_StockPictureAspect_holder(ratio.width, ratio.height) != FM_StockAspectHolder_NONE;
}

/* The selection's part of a proportion: 3:2 while stock's own setting holds it. */
static image_aspect_ratio_t held(image_aspect_ratio_t ratio)
{
    const image_aspect_ratio_t frame = IMAGE_ASPECT_RATIO(3, 2);
    return FM_StockPictureAspect_holder(ratio.width, ratio.height) == FM_StockAspectHolder_CAMERA &&
        place_of(frame) >= 0 ? frame : ratio;
}

static void hold(image_aspect_ratio_t ratio)
{
#if FM_STOCK_ASPECT_LISTED
    const int index = place_of(ratio);
    if (index >= 0) (void)FM_CaptureFormats_select((unsigned int)index);
#else
    shape_aspect_ratio = ratio;
#endif
}

#if FM_STOCK_ASPECT_MOVES_SAVED
static volatile bool moving;
#endif

bool FM_AspectChoice_select(image_aspect_ratio_t ratio)
{
    const image_aspect_ratio_t before = shape_aspect_ratio;
    if (!image_aspect_ratio_normalize(&ratio) || !FM_AspectChoice_available(ratio)) return false;
    hold(held(ratio));
    if (!FM_StockPictureAspect_set(ratio.width, ratio.height)) {
        hold(before);
        return false;
    }
#if FM_STOCK_ASPECT_MOVES_SAVED
    moving = false;
#endif
    FM_Focus_keepPointInFrame();
    save();
    return true;
}

#if FM_ASPECT_CHOICE_EDITABLE
void FM_AspectChoice_catalogEdited(image_aspect_ratio_t previous)
{
    /* The catalog moved the selection itself when it stopped offering it. */
    const image_aspect_ratio_t selected = shape_aspect_ratio;
#if defined(A7_CARD_TARGET)
    /* What stock holds is not in the catalog's hands: move only off a proportion not offered. */
    if (shape_aspect_ratio_enabled(previous)) {
        save();
        return;
    }
    (void)selected;
    if (!FM_AspectChoice_select(shape_aspect_ratio_nearest_enabled(previous))) save();
#else
    (void)previous;
    (void)FM_AspectChoice_select(selected);
#endif
}
#endif

#if FM_STOCK_ASPECT_LISTED
static bool (*feature_hidden)(void);

static bool selected(uint16_t ratio[2])
{
    const image_aspect_ratio_t selection = shape_aspect_ratio;
    ratio[0] = selection.width;
    ratio[1] = selection.height;
    return !feature_hidden();
}

/* A row chosen in stock's list is the selection when the catalog offers it. */
static void chosen(uint16_t width, uint16_t height)
{
    const int index = place_of(IMAGE_ASPECT_RATIO(width, height));
    if (index >= 0 && FM_CaptureFormats_select((unsigned int)index)) save();
}

bool FM_AspectChoice_canEditCustom(const uint16_t sides[2]) { return FM_CaptureFormats_canEditCustom(sides); }

bool FM_AspectChoice_editCustom(const uint16_t sides[2])
{
    if (!FM_CaptureFormats_editCustom(sides)) return false;
    const image_aspect_ratio_t selection = shape_aspect_ratio;
    (void)FM_StockPictureAspect_set(selection.width, selection.height);
    return true;
}

void FM_AspectChoice_join(volatile int *saved, bool (*hidden)(void))
{
    static const struct FM_StockAspectOwner owner = {selected, chosen};
    feature_hidden = hidden;
    FM_CaptureFormats_bindSelection(saved);
    FM_StockPictureAspect_bind(&owner);
}
#endif

#if FM_STOCK_ASPECT_MOVES_SAVED
/* Stock's setting holds 16:9 and 1:1 here. A document that names one (written before that, or by
 * another body) sets the camera once, on the UI task, where all stock property writes run. The
 * camera's own 16:9 or 1:1 wins: the owner chose it apart from the document. */
static void move_saved(void *context)
{
    const image_aspect_ratio_t ratio = shape_aspect_ratio;
    const struct FM_PictureAspect camera = FM_PictureShape_effectiveAspect((struct FM_PictureAspect){3, 2});
    (void)context;
    if (!moving) return;
    if (FM_StockPictureAspect_holder(ratio.width, ratio.height) == FM_StockAspectHolder_NONE) return;
    if ((camera.width == 3 && camera.height == 2) && !FM_StockPictureAspect_set(ratio.width, ratio.height)) return;
    moving = false;
    shape_aspect_ratio = IMAGE_ASPECT_RATIO(3, 2);
    save();
}

static void load_selection(image_aspect_ratio_t ratio)
{
    shape_aspect_ratio = ratio;
    moving = shape_native_aspect(ratio) != 1;
    if (moving) (void)FM_Tasks_onUi(move_saved, 0);
}

/* The document names a proportion its own catalog offers, so it is valid on the next start. */
static image_aspect_ratio_t stored_selection(void)
{
    image_aspect_ratio_t ratio = shape_aspect_ratio;
    if (shape_aspect_ratio_enabled(ratio)) return ratio;
    ratio = shape_aspect_ratio_current();
    return shape_aspect_ratio_enabled(ratio) ? ratio : shape_aspect_ratio_nearest_enabled(ratio);
}
#elif !FM_ASPECT_CHOICE_EDITABLE
/* A stored proportion that is not a preset here keeps the live one. */
static void load_selection(image_aspect_ratio_t ratio)
{
    if (place_of(ratio) >= 0) shape_aspect_ratio = ratio;
}
static image_aspect_ratio_t stored_selection(void) { return shape_aspect_ratio; }
#endif

#if FM_STOCK_ASPECT_MOVES_SAVED || !FM_ASPECT_CHOICE_EDITABLE
static void enroll_store(void)
{
    static const struct shape_aspect_store store = {load_selection, stored_selection};
    shape_register_aspect_store(&store);
}
FM_ON(FM_BootSettings, enroll_store);
#endif
#endif
