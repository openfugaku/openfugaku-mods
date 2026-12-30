/* What MATTE does to the next still. */
#include "matte_mod.h"
#include "fm_event.h"
#include "fm_features.h"
#include "fm_picture_effects.h"
#include "fm_still_effect_availability.h"
#include "shape_aspect.h"

#if FM_PICTURE_CANVAS_SCALES
FM_FEATURE("PHOTO BORDER");
#else
FM_FEATURE("MATTE");
#endif

#if FM_PICTURE_CANVAS_GROWS
X70_SHARED volatile int Matte_enabled;
X70_SHARED volatile int Matte_colorSetting;
X70_SHARED volatile int Matte_borderSetting;
X70_SHARED volatile int Matte_shrinkSetting;
X70_SHARED volatile unsigned short Matte_ratioWidth, Matte_ratioHeight;

static int enabled(void)
{
    return Matte_enabled == 1 && !FM_FEATURE_HIDDEN();
}

/* The capture's policy. A photo of a series goes without a matte. */
static void read_policy(struct MattePolicy *policy)
{
    if (!policy) return;
    policy->enabled = enabled() && !FM_PictureEffects_inSeries();
    policy->color = Matte_colorSetting >= 0 && Matte_colorSetting <= MATTE_COLOR_GRAY_50 ?
        (unsigned int)Matte_colorSetting : MATTE_COLOR_WHITE;
    policy->border = Matte_borderSetting > 0 ? (unsigned int)Matte_borderSetting : MATTE_BORDER_5_PERCENT;
    policy->shrink = Matte_shrinkSetting == 1;
    policy->ratio.width = Matte_ratioWidth;
    policy->ratio.height = Matte_ratioHeight;
}

struct matte_size Matte_borderSize(unsigned int border)
{
    switch (border) {
    case MATTE_BORDER_8_PX: case MATTE_BORDER_64_PX: case MATTE_BORDER_128_PX:
        return (struct matte_size){MATTE_SIZE_PIXELS, border};
    case MATTE_BORDER_10_PERCENT:
        return (struct matte_size){MATTE_SIZE_PERCENT, 10};
    case MATTE_BORDER_25_PERCENT:
        return (struct matte_size){MATTE_SIZE_PERCENT, 25};
    default:
        return (struct matte_size){MATTE_SIZE_PERCENT, 5};
    }
}

static struct matte_rgb rgb(unsigned int color)
{
    if (color == MATTE_COLOR_BLACK) return (struct matte_rgb){0, 0, 0};
    /* 50% gray in the sRGB values the saved JPEG carries. */
    if (color == MATTE_COLOR_GRAY_50) return (struct matte_rgb){128, 128, 128};
    return (struct matte_rgb){255, 255, 255};
}

/* The canvas a policy makes around a width x height photograph: the one rule the capture, the menu and the
 * MakerNote share. */
static bool compute(const struct MattePolicy *policy, unsigned int width, unsigned int height,
                    struct matte_geometry *out)
{
    static const struct matte_limits limits = FM_PICTURE_CANVAS_LIMITS;
    const unsigned int fit_pixels =
        policy->shrink && (unsigned long long)width * height <= 0xffffffffu ? width * height : 0;
    return matte_geometry_compute(width, height, Matte_borderSize(policy->border),
                                  policy->ratio.width && policy->ratio.height ? &policy->ratio : 0,
                                  fit_pixels, &limits, out) == 0;
}

/* RAW+JPEG and drive modes are outside this version. The still is
 * saved with the stock geometry and no matte. */
#define WITHOUT_MATTE (FM_StillEffectMode_RAW_ONLY | FM_StillEffectMode_RAW_JPEG | \
                       FM_StillEffectMode_CONTINUOUS | FM_StillEffectMode_HEIF)

static bool plan(unsigned int width, unsigned int height, struct FM_PictureCanvas *canvas)
{
    struct MattePolicy policy;
    read_policy(&policy);
    if (!policy.enabled ||
        (FM_Action_currentStillEffectModes() & (WITHOUT_MATTE | FM_StillEffectMode_UNKNOWN))) return false;
    canvas->color = rgb(policy.color);
    return compute(&policy, width, height, &canvas->geometry);
}
static void enroll(void) { FM_PictureShape_setCanvas(plan); }
FM_ON(FM_BootSettings, enroll);

/* The stock image size this shot would save, with a desqueeze's width. */
static void preview_source(unsigned int *width, unsigned int *height)
{
    image_aspect_ratio_t aspect = shape_aspect_ratio_current();
    unsigned int w = 4896, h = 3264, ratio;
    if (!image_size_dimensions((int)FM_PictureShape_imageSize(), aspect, &w, &h)) return;
    ratio = shape_desqueeze_jpeg && FM_Shape_ownedSettings() & 1u << SHAPE_JPEG ? shape_desqueeze_ratio() : 100;
    if (ratio > 100) w = ((w * ratio + 1599) / 1600) * 16;
    *width = w;
    *height = h;
}

int Matte_borderComposes(unsigned int border, unsigned int shrink)
{
    const struct MattePolicy policy = {1, MATTE_COLOR_WHITE, border, shrink, {Matte_ratioWidth, Matte_ratioHeight}};
    struct matte_geometry geometry;
    unsigned int width = 4896, height = 3264;
    preview_source(&width, &height);
    return compute(&policy, width, height, &geometry);
}

/* MATTE is in the photo's MakerNote only when the capture will draw it. Without SHRINK TO FIT a border can ask for
 * more than the encoder takes (10% and 25% at L 3:2); the capture then saves the photo unchanged. */
static void answer_effects(const struct FM_PictureEffectsAsked *asked)
{
    if (enabled() && !(FM_Action_currentStillEffectModes() & WITHOUT_MATTE) &&
        Matte_borderComposes(Matte_borderSetting > 0 ? (unsigned int)Matte_borderSetting : MATTE_BORDER_5_PERCENT,
                             Matte_shrinkSetting == 1))
        *asked->settings |= 1u << FM_PICTURE_EFFECTS_MATTE;
}
FM_ON(FM_PictureEffectsAsked, answer_effects);
#endif
