/* The matte section of FUJIMOD/SETTINGS.JSN (stored.h) over the settings of a camera with a color, a size and a ratio. */
#include "x70_settings.h"
#include "x70_json.h"
#include "fm_event.h"
#include "matte_mod.h"

#if FM_PICTURE_CANVAS_GROWS || FM_PICTURE_CANVAS_SCALES
static char settings_buffer[128];

#if FM_PICTURE_CANVAS_SCALES
/* The sizes the menu offers: every percent. */
static int offered(int border)
{
    int borders[MATTE_BORDER_PERCENTS];
    for (int i = 0; i < MATTE_BORDER_PERCENTS; ++i) borders[i] = MATTE_BORDER_PERCENT + 1 + i;
    return matte_stored_nearest(border, borders, MATTE_BORDER_PERCENTS);
}

static void take(const struct matte_stored *stored, int found)
{
    /* The longest side of a ratio that the layout takes; a longer one is the equal border. */
    enum { RATIO_SIDE = 1024 };
    const int fixed = stored->ratio == MATTE_RATIO_FIXED && stored->width <= RATIO_SIDE && stored->height <= RATIO_SIDE;
    /* Without a section, or with an empty one: the photo's own proportions. */
    if (!found || stored->ratio == MATTE_RATIO_AS_PHOTO) Matte_ratioKind = MATTE_RATIO_AS_PHOTO;
    else Matte_ratioKind = fixed ? MATTE_RATIO_FIXED : MATTE_RATIO_EQUAL;
    Matte_ratioWidth = (unsigned short)(fixed ? stored->width : 0);
    Matte_ratioHeight = (unsigned short)(fixed ? stored->height : 0);
    Matte_shrinkSetting = stored->shrink != MATTE_SHRINK_OFF;
}

/* SHRINK TO FIT is said either way. A border that is OFF names no size, and this camera's own defaults write nothing. */
static void give(struct matte_stored *stored)
{
    stored->shrink = Matte_shrinkSetting ? MATTE_SHRINK_ON : MATTE_SHRINK_OFF;
    stored->ratio = Matte_ratioKind;
    if (stored->enabled) return;
    stored->border = MATTE_BORDER_5_PERCENT;
    if (stored->color == MATTE_COLOR_WHITE && stored->ratio == MATTE_RATIO_AS_PHOTO && stored->shrink == MATTE_SHRINK_ON)
        *stored = (struct matte_stored)MATTE_STORED_DEFAULT;
}
#else
/* The sizes the menu offers. */
static int offered(int border)
{
    static const int borders[6] = {MATTE_BORDER_8_PX, MATTE_BORDER_64_PX, MATTE_BORDER_128_PX,
                                   MATTE_BORDER_5_PERCENT, MATTE_BORDER_10_PERCENT, MATTE_BORDER_25_PERCENT};
    return matte_stored_nearest(border, borders, 6);
}

static void take(const struct matte_stored *stored, int found)
{
    (void)found;
    /* 0:0 is OFF, the equal border. The photo's own proportions are not offered here and read as that too. */
    Matte_ratioWidth = (unsigned short)stored->width;
    Matte_ratioHeight = (unsigned short)stored->height;
    Matte_shrinkSetting = stored->shrink == MATTE_SHRINK_ON;
}

static void give(struct matte_stored *stored)
{
    if (stored->width && stored->height) stored->ratio = MATTE_RATIO_FIXED;
}
#endif

static int decode(const char *text, int length)
{
    struct matte_stored stored;
    const int found = matte_stored_read(text, length, &stored);
    if (found < 0) return -22;
    Matte_enabled = stored.enabled;
    Matte_colorSetting = stored.color;
    Matte_borderSetting = offered(stored.border);
    take(&stored, found);
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    struct matte_stored stored = {Matte_enabled, Matte_colorSetting, Matte_borderSetting, Matte_shrinkSetting,
                                  MATTE_RATIO_EQUAL, Matte_ratioWidth, Matte_ratioHeight};
    give(&stored);
    return matte_stored_write(writer, &stored);
}

FM_NATIVE_SETTINGS_SECTION(Matte_settings, WHEN_READY, "matte",
                           decode, encode, settings_buffer, sizeof settings_buffer, 0);
#endif
