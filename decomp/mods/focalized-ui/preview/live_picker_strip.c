/* The film simulation picker as the live picker draws it: the stock strip's
 * 50 px pitch and 46 px badges, with the STANDARD badge focused and its name
 * card. Each badge is the stock choice record's 36x36 vector drawn through
 * the picker place's paints.
 *
 *   mise run focal-preview -- decomp/mods/focalized-ui/preview/live_picker_strip.c \
 *       --function live_picker_strip --out /tmp/live-picker-strip.png */
#include "focal_components.h"

#include "picker_paints_x70_110.h"

#include <string.h>

/* stock's FILM SIMULATION choice table, record words 5 and 6 (emulator
 * readback 2026-11-24). */
struct preview_option {
    unsigned int artwork;
    const char *name;
};

static const struct preview_option preview_options[] = {
    {0xff00042au, "STANDARD"},
    {0xff00042cu, "VIVID"},
    {0xff000422u, "SOFT"},
    {0xff000427u, "CLASSIC CHROME"},
    {0xff000428u, "PRO Neg. Hi"},
    {0xff000429u, "PRO Neg. Std"},
    {0xff000426u, "MONOCHROME"},
    {0xff000425u, "MONOCHROME+Ye FILTER"},
    {0xff000424u, "MONOCHROME+R FILTER"},
    {0xff000423u, "MONOCHROME+G FILTER"},
    {0xff00042bu, "SEPIA"},
};

#define OPTIONS (sizeof preview_options / sizeof preview_options[0])

static struct Focal_PickerOption options[OPTIONS];

static void fixture(void)
{
    static int built;
    if (built) return;
    built = 1;
    const unsigned int paint_set = Focalized_filmBadgePaintSet();
    for (unsigned int i = 0; i < OPTIONS; ++i) {
        memset(&options[i], 0, sizeof options[i]);
        Focal_textSet(&options[i].name, preview_options[i].name);
        options[i].artwork = preview_options[i].artwork;
        options[i].artwork_width = 36;
        options[i].artwork_height = 36;
        options[i].paint_set = paint_set;
    }
}

static void option(const void *context, uint32_t index, struct Focal_PickerOption *out)
{
    (void)context;
    *out = options[index < OPTIONS ? index : 0];
}

static const struct Focal_LivePickerSource source = {.option = option};

void live_picker_strip(const void *props)
{
    (void)props;
    fixture();
    struct Focal_Text title = {0}, name = {0};
    Focal_textSet(&title, "FILM SIMULATION");
    Focal_textSet(&name, preview_options[0].name);
    FOCAL_THEME(&Focal_Theme_x100vi) {
        CLAY(FOCAL_ID("page"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(720), CLAY_SIZING_FIXED(480)}},
            .backgroundColor = Focal_Theme_x100vi.background,
        }) {
            FOCAL_LIVE_PICKER(.source = &source, .count = (unsigned int)OPTIONS,
                              .current = 0, .focus = {.index = 0, .serial = 1},
                              .title = title, .name = name,
                              .accent = FOCAL_ACCENT_RED);
        }
    }
}
