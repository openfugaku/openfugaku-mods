/* TONE CURVE over live view, Focal's page for the tone-curve mod's row
 * (tone-curve/xpp). The mod owns the values, the preview and the commit; this
 * page draws them as the X70's screen did — HIGHLIGHTS on the left, SHADOWS on
 * the right, one vertical scale each — in Focal's theme, over the live view
 * (the window composes the page over it, as it does the live picker's), and
 * routes its keys through Focal's control layer.
 *
 * The resident controller calls this renderer only while the page is open. */
#include "xt20_tone_curve_page.h"
#include "focal_components.h"
#include "focal_footer.h"
#include "focal_ui.h"
#include <string.h>

extern int tone_curve_xpp_selected(void) __attribute__((weak));
extern int tone_curve_xpp_value(unsigned int item) __attribute__((weak));
extern int tone_curve_xpp_locked(unsigned int item) __attribute__((weak));
extern int tone_curve_xpp_min(void) __attribute__((weak));
extern int tone_curve_xpp_max(void) __attribute__((weak));
extern int tone_curve_xpp_unit(void) __attribute__((weak));
extern void tone_curve_xpp_value_text(char *out, int value) __attribute__((weak));
extern const char *tone_curve_xpp_name(unsigned int item) __attribute__((weak));

enum {
    TONE_CURVE_ITEMS_ = 2,
    /* The page's bands, on the 480-pixel screen: the live picker's title band at
     * the top, the key bar at the bottom (theme->key_action height + bottom), the
     * captions 24 px below the title and the scales ending 24 px above the bar. */
    TC_CAPTION_GAP = 24, TC_FOOTER_GAP = 24, TC_CAPTION_TO_SCALE = 8,
    TC_RAIL = 2, TC_TICK_SHORT = 10, TC_TICK_LONG = 18, TC_TICK_ZERO = 26,
    TC_MARKER = 12, TC_VALUE_GAP = 23, TC_VALUE_BOX = 150, TC_LABEL_BOX = 60,
};

/* A solid rectangle of the page (the rail, a tick, the marker). */
static void bar(Clay_ElementId id, float x, float y, float width, float height, Clay_Color ink)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .backgroundColor = ink,
    }) {}
}

/* Text in a fixed box at (x, y), centered vertically. */
static void words(Clay_ElementId id, float x, float y, float width, float height,
                  const char *text, unsigned short size, Clay_Color ink,
                  Clay_TextAlignment alignment)
{
    Clay_String shown = {.chars = text, .length = (int32_t)strlen(text)};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)},
                   .childAlignment = {.x = alignment == CLAY_TEXT_ALIGN_RIGHT ?
                                          CLAY_ALIGN_X_RIGHT : CLAY_ALIGN_X_CENTER,
                                      .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
    }) {
        CLAY_TEXT(Focal_text(shown.chars, (unsigned int)shown.length),
            CLAY_TEXT_CONFIG({.fontSize = size, .textColor = ink,
                              .wrapMode = CLAY_TEXT_WRAP_NONE, .textAlignment = alignment}));
    }
}

struct tc_bands {
    float caption_y, caption_size, scale_top, scale_bottom;
};

static struct tc_bands bands(const struct Focal_Theme *theme, float height)
{
    struct tc_bands out;
    out.caption_size = (float)theme->title_page_size;
    out.caption_y = (float)theme->title_height + (float)TC_CAPTION_GAP;
    out.scale_top = out.caption_y + out.caption_size + (float)TC_CAPTION_TO_SCALE;
    out.scale_bottom = height - (float)(theme->key_action.height + theme->key_action.bottom) -
        (float)TC_FOOTER_GAP;
    return out;
}

static float level_y(const struct tc_bands *band, int step, int minimum, int span)
{
    return band->scale_bottom -
        (float)(step - minimum) * (band->scale_bottom - band->scale_top) / (float)span;
}

/* One row's scale: its caption, rail, ticks, integer labels, marker and value. */
static void scale(unsigned int item, int unit, int minimum, int maximum,
                  int value, int locked, int focused, float centre,
                  const struct tc_bands *band)
{
    const struct Focal_Theme *theme = Focal_theme();
    /* The focused scale's caption, marker and value carry the focus color; its
     * rail, ticks and labels stay in the text color. An unfocused scale dims to
     * the group's secondary ink; a locked one takes the disabled ink. */
    const Clay_Color focus = theme->accent_red;
    const Clay_Color rail = focused ? theme->text :
        locked ? theme->text_disabled : theme->group.secondary;
    const Clay_Color mark = focused ? focus :
        locked ? theme->text_disabled : theme->group.secondary;
    const float value_size = theme->picker.name_size < theme->text_size ?
        (float)theme->picker.name_size : (float)theme->text_size;
    const int span = (maximum - minimum) * unit;
    const char *name = tone_curve_xpp_name ? tone_curve_xpp_name(item) :
        (item ? "SHADOWS" : "HIGHLIGHTS");
    char text[8];
    int step;
    if (span <= 0) return;
    words(FOCAL_IDI("tone-curve-name", item), centre - 180.0f, band->caption_y, 360.0f,
          band->caption_size, name, (unsigned short)band->caption_size, mark,
          CLAY_TEXT_ALIGN_CENTER);
    bar(FOCAL_IDI("tone-curve-rail", item), centre - TC_RAIL / 2.0f, band->scale_top,
        TC_RAIL, band->scale_bottom - band->scale_top, rail);
    for (step = minimum * unit; step <= maximum * unit; ++step) {
        const int whole = step % unit == 0;
        /* The tick widths, centered on the rail: 10 px, 18 px at an
         * integer, 26 px at 0 (half-lengths below). */
        const int half = (!whole ? TC_TICK_SHORT : step == 0 ? TC_TICK_ZERO : TC_TICK_LONG) / 2;
        const unsigned int key = item * 256u + (unsigned int)(step + 128);
        float y = level_y(band, step, minimum * unit, span);
        bar(FOCAL_IDI("tone-curve-tick", key), centre - half, y,
            2.0f * half, whole ? 2.0f : 1.0f, rail);
        if (!whole) continue;
        {
            int v = step / unit, at = 0;
            if (v > 0) text[at++] = '+';
            else if (v < 0) text[at++] = '-', v = -v;
            text[at++] = (char)('0' + v % 10);
            text[at] = 0;
        }
        words(FOCAL_IDI("tone-curve-label", key), centre + half + 6.0f,
              y - theme->popup_tag_size / 2.0f, TC_LABEL_BOX,
              (float)theme->popup_tag_size, text, theme->popup_tag_size, rail,
              CLAY_TEXT_ALIGN_LEFT);
    }
    {
        const float y = level_y(band, value, minimum * unit, span);
        char value_text[8];
        if (tone_curve_xpp_value_text) tone_curve_xpp_value_text(value_text, value);
        else value_text[0] = 0;
        bar(FOCAL_IDI("tone-curve-marker", item), centre - TC_MARKER / 2.0f,
            y - TC_MARKER / 2.0f, TC_MARKER, TC_MARKER, mark);
        /* The text ends TC_VALUE_GAP left of the rail, clear of the 26-pixel zero tick. */
        words(FOCAL_IDI("tone-curve-value", item),
              centre - (float)TC_VALUE_GAP - (float)TC_VALUE_BOX, y - value_size / 2.0f,
              (float)TC_VALUE_BOX, value_size, value_text, (unsigned short)value_size,
              mark, CLAY_TEXT_ALIGN_RIGHT);
    }
}

static void hint_selected(void *context, unsigned int index)
{
    (void)context;
    if (index == 0) Focalized_xt20ToneCurveApply();
    else Focalized_xt20ToneCurveBack();
}

static const struct Focal_KeyActionRowDelegate xt20_tone_curve_hint_delegate = {
    .selected = hint_selected,
};

static const struct Focal_FooterHint xt20_tone_curve_hint[2] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

static void draw_page(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_ElementId page = CLAY_ID("focalized-xt20-tone-curve");
    const float width = Focal_screenSize().width;
    const float height = Focal_screenSize().height;
    const struct tc_bands band = bands(theme, height);
    const int unit = tone_curve_xpp_unit && tone_curve_xpp_unit() > 0 ? tone_curve_xpp_unit() : 1;
    const int minimum = tone_curve_xpp_min ? tone_curve_xpp_min() : -2;
    const int maximum = tone_curve_xpp_max ? tone_curve_xpp_max() : 2;
    const int selected = tone_curve_xpp_selected ? tone_curve_xpp_selected() : 0;
    unsigned int item;
    FOCAL_COMPONENT(Focalized_XT20ToneCurve) {
        FOCAL_CONTROL(page, &Focalized_xt20ToneCurveControl,
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
            /* No panel of its own: the page stays transparent so the window shows
             * live view behind it, as the live picker's page does. */
            FOCAL_LAYER(FOCAL_ID("panel"),
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            ) {
                struct Focal_Row title = {.label = {.utf8 = "TONE CURVE"}};
                CLAY(FOCAL_ID("title"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = -1},
                }) {
                    FOCAL_POPUP_TITLE_BAR(.title = &title,
                                          .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
                }
                for (item = 0; item < TONE_CURVE_ITEMS_; ++item) {
                    const float centre = width * (item ? 0.75f : 0.25f);
                    const int locked = tone_curve_xpp_locked ? tone_curve_xpp_locked(item) : 0;
                    const int value = tone_curve_xpp_value ? tone_curve_xpp_value(item) : 0;
                    scale(item, unit, minimum, maximum, value, locked,
                          (int)item == selected, centre, &band);
                }
                FOCAL_KEY_ACTION_ROW(
                    .hints = xt20_tone_curve_hint, .count = 2,
                    .placement = FOCAL_KEY_ACTION_PICKER,
                    .anchor = page.id,
                    .delegate = &xt20_tone_curve_hint_delegate,
                );
            }
        }
    }
}

void (*const Focalized_xt20ToneCurveDrawPage)(void) = draw_page;
