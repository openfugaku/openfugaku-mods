/* The screen section of FUJIMOD/SETTINGS.JSN: one owner for the values of ASPECT RATIO,
 * SURROUND VIEW, DESQUEEZE, DESQUEEZE JPEG and FRAMING GUIDELINE. A setting takes part once its
 * feature registers it; the others keep what the document holds. */
#include "shape_aspect.h"
#include "fm_feature_events.h"
#include "fm_features.h"
#include "fm_picture_aspect.h"
#include "fm_desqueeze_choices.h"
#include "x70_json.h"
#include "x70_settings.h"
#include <string.h>

FM_NOTICE_EVENT_DEFINE(FM_ShapeSettingsLoaded)

X70_SHARED volatile int shape_surround_view = SHAPE_BLACK;
X70_SHARED volatile int shape_desqueeze;
X70_SHARED volatile int shape_desqueeze_jpeg = 1;      /* means something only while DESQUEEZE JPEG owns it */
X70_SHARED volatile int shape_guide = -1;
X70_SHARED static unsigned int registered, features[SHAPE_GUIDELINE + 1];
X70_SHARED static const struct shape_aspect_store *aspect_store;
X70_SHARED static const struct shape_stock_guide *stock_guide;

void shape_register_feature(enum shape_setting setting, unsigned int feature)
{
    registered |= 1u << setting;
    features[setting] = feature;
    if (setting == SHAPE_JPEG && feature && fm_feature_hidden(feature)) shape_desqueeze_jpeg = 0;
}

void shape_register_aspect_store(const struct shape_aspect_store *store) { aspect_store = store; }
void shape_register_stock_guide(const struct shape_stock_guide *guide) { stock_guide = guide; }

/* Registered settings whose feature is shown. */
unsigned int FM_Shape_ownedSettings(void)
{
    unsigned int setting, mask = registered;
    for (setting = 0; setting <= SHAPE_GUIDELINE; ++setting)
        if (features[setting] && fm_feature_hidden(features[setting])) mask &= ~(1u << setting);
    return mask;
}

int FM_Shape_hasRows(void) { return !registered || FM_Shape_ownedSettings() != 0; }

image_aspect_ratio_t shape_aspect_ratio_current(void)
{
    image_aspect_ratio_t selected = shape_aspect_ratio;
    struct FM_PictureAspect effective = FM_PictureShape_effectiveAspect(
        (struct FM_PictureAspect){selected.width, selected.height});
    return IMAGE_ASPECT_RATIO(effective.width, effective.height);
}

unsigned int shape_desqueeze_ratio(void)
{
    int ratio = shape_desqueeze;
    return ratio > 100 ? (unsigned int)ratio : 100;
}

/* What an open picker shows, apart from the committed values: no setting, profile or saved
 * value changes until the choice is applied, and ending the preview gives the committed
 * values back. */
X70_SHARED static volatile unsigned int previewing;
X70_SHARED static volatile image_aspect_ratio_t preview_aspect;
X70_SHARED static volatile int preview_surround, preview_guide;

void shape_preview_aspect(image_aspect_ratio_t ratio)
{
    preview_aspect = ratio;
    previewing = 1u << SHAPE_ASPECT;
}

void shape_preview_surround(int surround)
{
    preview_surround = surround;
    previewing = 1u << SHAPE_SURROUND;
}

void shape_preview_guide(int guide)
{
    preview_guide = guide;
    previewing = 1u << SHAPE_GUIDELINE;
}

void shape_preview_end(void) { previewing = 0; }

int shape_guideline_preview(int *guide)
{
    if (!(previewing & 1u << SHAPE_GUIDELINE)) return 0;
    *guide = preview_guide;
    return 1;
}

int shape_framing_preview(image_aspect_ratio_t *aspect, int *surround)
{
    unsigned int active = previewing;
    *aspect = shape_aspect_ratio_current();
    *surround = shape_surround_view;
    if (active & 1u << SHAPE_ASPECT) *aspect = preview_aspect;
    if (active & 1u << SHAPE_SURROUND) *surround = preview_surround;
    return active != 0;
}

static const int ratios[] = {FM_DESQUEEZE_CHOICES(FM_DESQUEEZE_RATIO)};
_Static_assert(SETTINGS_SCREEN_DESQUEEZE_OFF == 1 && SETTINGS_SCREEN_DESQUEEZE_1_25_X == 2 &&
               SETTINGS_SCREEN_DESQUEEZE_1_33_X == 3 && SETTINGS_SCREEN_DESQUEEZE_1_5_X == 4 &&
               SETTINGS_SCREEN_DESQUEEZE_1_6_X == 5 && SETTINGS_SCREEN_DESQUEEZE_1_8_X == 6 &&
               SETTINGS_SCREEN_DESQUEEZE_2_X == (int)FM_DESQUEEZE_COUNT,
               "DESQUEEZE choices follow the saved screen enum");
/* The added guides are saved as their guide numbers. */
_Static_assert((int)SETTINGS_SCREEN_FRAMING_GUIDELINE_GOLDEN_RATIO == (int)SHAPE_GUIDE_FIRST &&
               (int)SETTINGS_SCREEN_FRAMING_GUIDELINE_DYNAMIC_SYMMETRY == (int)SHAPE_GUIDE_LAST,
               "Guide numbers follow the saved screen enum");

/* The names the document gives stock's own guides, in enum shape_stock_guide_choice order. */
static const settings_screen_framing_guideline_t stock_guides[] = {
    [SHAPE_STOCK_GRID_9] = SETTINGS_SCREEN_FRAMING_GUIDELINE_OFF,
    [SHAPE_STOCK_GRID_24] = SETTINGS_SCREEN_FRAMING_GUIDELINE_GRID_9,
    [SHAPE_STOCK_HD_FRAMING] = SETTINGS_SCREEN_FRAMING_GUIDELINE_HD,
};

/* The owned settings last applied; ~0 before the document is read. */
X70_SHARED static unsigned int applied_owned = ~0u;

/* A hidden feature's settings at their defaults. */
static void apply_defaults(unsigned int mask)
{
    if (mask & 1u << SHAPE_ASPECT) shape_aspect_ratio = IMAGE_ASPECT_RATIO(3, 2);
    if (mask & 1u << SHAPE_SURROUND) shape_surround_view = SHAPE_BLACK;
    if (mask & 1u << SHAPE_DESQUEEZE) shape_desqueeze = 0;
    if (mask & 1u << SHAPE_JPEG) shape_desqueeze_jpeg = 0;
}

static void apply_owned(const settings_screen_t *values, unsigned int mask)
{
    if (mask & 1u << SHAPE_ASPECT) {
        if (aspect_store) aspect_store->load(values->aspect_ratio);
        else shape_aspect_ratio = values->aspect_ratio;
    }
    if (mask & 1u << SHAPE_SURROUND && values->surround) shape_surround_view = (int)values->surround - 1;
    if (mask & 1u << SHAPE_DESQUEEZE && values->desqueeze) shape_desqueeze = ratios[values->desqueeze - 1];
    if (mask & 1u << SHAPE_JPEG) shape_desqueeze_jpeg = values->desqueeze_jpeg;
    if (mask & 1u << SHAPE_GUIDELINE) {
        const int guide = (int)values->framing_guideline;
        unsigned int i;
        shape_guide = guide >= SHAPE_GUIDE_FIRST && guide <= SHAPE_GUIDE_LAST ? guide : -1;
        for (i = 0; shape_guide < 0 && i < sizeof stock_guides / sizeof *stock_guides; ++i)
            if ((int)stock_guides[i] == guide && stock_guide && stock_guide->restore)
                stock_guide->restore((enum shape_stock_guide_choice)i);
    }
    FM_ShapeSettingsLoaded_emit();
}

void FM_Shape_applyPreparedSettings(const settings_screen_t *candidate)
{
    FM_Shape_loadCatalog(candidate);
    applied_owned = FM_Shape_ownedSettings();
    apply_defaults(registered & ~applied_owned);
    apply_owned(candidate, applied_owned);
}

static int decode(const char *text, int length)
{
    settings_screen_t candidate;
    if (FM_Shape_prepareSettings(&candidate, text, length) < 0) return -22;
    FM_Shape_applyPreparedSettings(&candidate);
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    const unsigned int owned = FM_Shape_ownedSettings();
    settings_screen_t candidate;
    int choice;
    FM_Shape_screenSnapshot(&candidate);
    if (owned & 1u << SHAPE_ASPECT) {
        candidate.aspect_ratio = aspect_store ? aspect_store->store() : shape_aspect_ratio;
        /* A picker without the editor can select a preset hidden on another body. */
        FM_Shape_selectInDocument(&candidate, candidate.aspect_ratio);
    }
    if (owned & 1u << SHAPE_SURROUND) candidate.surround = (settings_screen_surround_t)(shape_surround_view + 1);
    if (owned & 1u << SHAPE_JPEG) candidate.desqueeze_jpeg = !!shape_desqueeze_jpeg;
    for (choice = 0; choice < FM_DESQUEEZE_COUNT; ++choice)
        if (ratios[choice] == shape_desqueeze) break;
    if (choice == FM_DESQUEEZE_COUNT) return -22;
    if (owned & 1u << SHAPE_DESQUEEZE) candidate.desqueeze = (settings_screen_desqueeze_t)(choice + 1);
    if (owned & 1u << SHAPE_GUIDELINE) {
        int guide = shape_guide;
        if (guide < SHAPE_GUIDE_FIRST || guide > SHAPE_GUIDE_LAST)
            guide = (int)stock_guides[stock_guide ? stock_guide->read() : SHAPE_STOCK_GRID_9];
        candidate.framing_guideline = (settings_screen_framing_guideline_t)guide;
    }
    return json_emit_settings_screen(&candidate, 0, writer);
}

static char buffer[4096] X70_JSON_FILE_BUFFER(shape_settings);
FM_NATIVE_SETTINGS_SECTION(shape_settings, WHEN_READY, "screen", decode, encode, buffer, sizeof buffer, 0);

/* Only settings whose feature was just shown or hidden change; the others keep their live
 * values. */
static void features_changed(void)
{
    unsigned int now = FM_Shape_ownedSettings();
    unsigned int changed = (applied_owned == ~0u ? registered : applied_owned) ^ now;
    settings_screen_t values;
    applied_owned = now;
    if (!changed) return;
    FM_Shape_screenSnapshot(&values);
    apply_defaults(changed & ~now);
    apply_owned(&values, changed & now);
    FM_NativeSettingsPublish(&shape_settings);
}
FM_ON(FM_FeaturesChanged, features_changed);
