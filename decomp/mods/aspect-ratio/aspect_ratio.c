/* ASPECT RATIO: the proportion stills are saved in. */
#include "fm_action_declare.h"
#include "fm_aspect_choice.h"
#include "fm_aspect_presets.h"
#include "fm_capture_formats.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_menu_declare.h"
#include "fm_still_shape.h"
#include "shape_aspect.h"
#include "shape_framing.h"
#include <string.h>

FM_FEATURE("ASPECT RATIO");

#if !FM_ASPECT_CHOICE_MENU && !FM_PICTURE_ASPECTS_OF_STOCK
#error "ASPECT RATIO: this body has no part that sets its still aspect (stock-settings picture-aspect)"
#endif

#if FM_PICTURE_ASPECTS_OF_STOCK
/* The selection's place in the preset table: the build's choice, until the menus or the SD card
 * give another. */
volatile int FM_Aspect_saved = FM_SAVED_ASPECT;
#endif

#if FM_STOCK_ASPECT_CROPPED
/* The still is cropped to the selection. Where stock takes the proportion itself there is no
 * crop to ask for. */
static void select_aspect(const struct FM_CaptureFormatsQuery *event)
{
#if FM_PICTURE_ASPECTS_OF_STOCK
    unsigned short pair[2];
    unsigned int aspect = __atomic_load_n(&FM_Aspect_saved, __ATOMIC_RELAXED);
    if (aspect == FM_CAPTURE_3_2 || !FM_CaptureFormats_aspect(aspect, pair) || FM_FEATURE_HIDDEN()) return;
    event->selection->aspect_width = pair[0];
    event->selection->aspect_height = pair[1];
#else
    image_aspect_ratio_t selected = shape_aspect_ratio;
    event->selection->aspect_width = selected.width;
    event->selection->aspect_height = selected.height;
#endif
}
FM_ON(FM_CaptureFormatsQuery, select_aspect);
#endif

#if FM_ASPECT_CHOICE_MENU
/* The build reads .option_limit as a number. */
#if FM_ASPECT_CHOICE_EDITABLE
#define ASPECT_RATIO_OPTION_LIMIT 19
_Static_assert(ASPECT_RATIO_OPTION_LIMIT == SHAPE_ASPECT_RATIO_CAPACITY, "Count every ratio slot");
#else
#define ASPECT_RATIO_OPTION_LIMIT 11
#endif

static char captions[ASPECT_RATIO_OPTION_LIMIT][SHAPE_ASPECT_RATIO_LABEL_SIZE];

#if !defined(A7_CARD_TARGET) && !FM_PICTURE_ASPECTS_OF_STOCK
/* The picker shows the ratio's name; Q uses a separate value picture, which is wider than the
 * picker's icon column. */
#include "x70_bitmaps.h"
#include "x70_resources.h"
#define DECLARE_ICON(width, height, ...) extern const struct x70_bitmap_resource shape_aspect_##width##_##height##_icon;
FM_ASPECT_CATALOG(DECLARE_ICON)
#undef DECLARE_ICON
static const struct x70_bitmap_resource *const icons[] = {
#define ICON_ENTRY(width, height, ...) &shape_aspect_##width##_##height##_icon,
    FM_ASPECT_CATALOG(ICON_ENTRY)
#undef ICON_ENTRY
};
_Static_assert(sizeof icons / sizeof icons[0] == SHAPE_PRESET_ASPECT_RATIO_COUNT, "Map every preset icon");
/* Each computed option owns its text picture: Q can retain pictures for
 * several values at once. The caption storage is also the saved-name storage. */
#define ASPECT_Q_TEXT(index) { .magic = X70_TEXT_RESOURCE_MAGIC, .text = captions[index], .fit_width = 80 }
static const struct x70_text_resource aspect_q_text[] = {
    ASPECT_Q_TEXT(0), ASPECT_Q_TEXT(1), ASPECT_Q_TEXT(2), ASPECT_Q_TEXT(3),
    ASPECT_Q_TEXT(4), ASPECT_Q_TEXT(5), ASPECT_Q_TEXT(6), ASPECT_Q_TEXT(7),
    ASPECT_Q_TEXT(8), ASPECT_Q_TEXT(9), ASPECT_Q_TEXT(10), ASPECT_Q_TEXT(11),
    ASPECT_Q_TEXT(12), ASPECT_Q_TEXT(13), ASPECT_Q_TEXT(14), ASPECT_Q_TEXT(15),
    ASPECT_Q_TEXT(16), ASPECT_Q_TEXT(17), ASPECT_Q_TEXT(18),
};
#undef ASPECT_Q_TEXT
_Static_assert(sizeof aspect_q_text / sizeof aspect_q_text[0] == ASPECT_RATIO_OPTION_LIMIT,
               "Give every computed ratio its own Q text picture");
static uint32_t q_picture(unsigned int index)
{
    const int preset = FM_AspectChoice_preset(index);
    return preset >= 0 && preset < (int)(sizeof icons / sizeof icons[0]) ?
        X70_RESOURCE_ID(*icons[preset]) : X70_RESOURCE_ID(aspect_q_text[index]);
}
#else
static uint32_t q_picture(unsigned int index) { (void)index; return 0; }
#endif

static int aspect_count(uint32_t item) { (void)item; return (int)FM_AspectChoice_count(); }

void shape_aspect_ratio_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    const char *label;
    unsigned int used = 0;
    (void)item;
    if (index < 0 || index >= ASPECT_RATIO_OPTION_LIMIT || index >= aspect_count(0)) return;
    label = captions[index];
    FM_AspectChoice_label((unsigned int)index, captions[index]);
    while (label[used] && used + 1 < sizeof out->caption.utf8) {
        out->caption.utf8[used] = label[used];
        ++used;
    }
    out->caption.utf8[used] = 0;
    out->caption.resource = 0;
    /* The option's place in the list. */
    out->key = (uint32_t)index;
    out->allowed = FM_AspectChoice_available(FM_AspectChoice_at((unsigned int)index));
    out->name = captions[index];
    out->q_artwork.value = q_picture((unsigned int)index);
    if (out->q_artwork.value) out->q_artwork.kind = FM_IconKind_ARTWORK;
}

int shape_aspect_ratio_read(uint32_t item) { (void)item; return FM_AspectChoice_currentIndex(); }

enum FM_Result shape_aspect_ratio_write(uint32_t item, int value)
{
    image_aspect_ratio_t ratio;
    (void)item;
    if (value < 0 || value >= aspect_count(0)) return FM_Result_REJECTED;
    ratio = FM_AspectChoice_at((unsigned int)value);
#if defined(A7_CARD_TARGET)
    /* Stock's chooser applies the option it opened with too: that is no change. */
    if (image_aspect_ratio_equal(ratio, FM_AspectChoice_current())) return FM_Result_DONE;
#endif
    return FM_AspectChoice_select(ratio) ? FM_Result_DONE : FM_Result_REJECTED;
}

/* The row's value: the ratio alone. */
void shape_aspect_value_text(struct FM_Text *out)
{
    image_aspect_ratio_format(FM_AspectChoice_current(), out->utf8);
    out->resource = 0;
}

static enum FM_Result preview_aspect(uint32_t item, int value)
{
    (void)item;
    if (value < 0 || value >= aspect_count(0)) return FM_Result_REJECTED;
    shape_preview_aspect(FM_AspectChoice_at((unsigned int)value));
    return FM_Result_DONE;
}
static void end_aspect_preview(uint32_t item) { (void)item; shape_preview_end(); }

/* Every preset's caption, the ones turned off included. */
static bool preset_caption(unsigned int index, struct FM_Text *out)
{
    unsigned int place;
    for (place = 0; place < shape_aspect_ratio_count(0); ++place)
        if (shape_aspect_ratio_preset_at(place, 0) == (int)index) {
            shape_aspect_ratio_label_at(place, 0, out->utf8);
            return true;
        }
    return false;
}

enum FM_MenuStatus AspectRatio_status(void)
{
    return FM_AspectChoice_offered() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

FM_ACTION(shape_aspect, .label = "ASPECT RATIO", .name = "aspect_ratio",
          .preview = preview_aspect, .preview_end = end_aspect_preview,
          .read = shape_aspect_ratio_read, .write = shape_aspect_ratio_write,
          .count = aspect_count, .option = shape_aspect_ratio_option, .preset_caption = preset_caption,
          .option_limit = ASPECT_RATIO_OPTION_LIMIT,
          .assign = FM_ASSIGN_Q | FM_ASSIGN_FN | FM_ASSIGN_CONTROL,
          .short_label = "ASPECT RATIO");
FM_MENU(shape_aspect, VALUE(shape_aspect, TEXT(shape_aspect_value_text), STATUS(AspectRatio_status)));
#if FM_STOCK_ASPECT_ROW_AFTER_SIZE
FM_MENU_ATTACH(shape_aspect, AFTER(shooting.image_size));
#elif FM_PICTURE_ASPECTS_OF_STOCK
FM_MENU_ATTACH(shape_aspect, OPTIONAL(IN(shape)), ORDER(1));
#else
FM_MENU_ATTACH(shape_aspect, IN(shape), ORDER(1));
#endif

/* The selected proportion on the shooting display. */
static void answer(const struct FM_StockDisplayFramingQuery *query) { shape_answer_framing(query); }
FM_ON(FM_StockDisplayFramingQuery, answer);

#if FM_STOCK_ASPECT_LISTED
static bool hidden(void) { return FM_FEATURE_HIDDEN(); }
static void start(void) { FM_AspectChoice_join(&FM_Aspect_saved, hidden); }
#else
static void start(void) { shape_register(SHAPE_ASPECT); }
#endif
FM_ON(FM_BootSettings, start);
#endif
