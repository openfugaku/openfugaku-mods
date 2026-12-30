/* Interactive Tone Curve editor for XP4 (X-T3, X-T4, X-S10): HIGHLIGHTS on the left,
 * SHADOWS on the right, over the dimmed/live view, using Focal UI's popup title bar,
 * key action row (SET / CANCEL), D-pad/dial control, and touchscreen tap support.
 * The settings and their keys are the target's (xt3_tone_curve.h); a target that names
 * neither setting never opens the editor.
 *
 * Values are in units of 1/unit step: whole steps alone, half steps where the target's TONE CURVE
 * row has half keys (XPP_TONE_CURVE_HALF_KEYS) or with the tone-steps mod, whose extra keys of the
 * same two properties take the path its HIGHLIGHT TONE picker takes. */
#include "xt3_tone_curve.h"
#include "focal_components.h"
#include "focal_footer.h"
#include "focal_gesture.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "focal_xpp_menu_model.h"
#include <string.h>

#define XT3_TC_HIGHLIGHT_PROP FOCALIZED_XT3_TONE_HIGHLIGHT
#define XT3_TC_SHADOW_PROP FOCALIZED_XT3_TONE_SHADOW

enum {
    XT3_TC_MIN = -2,
    XT3_TC_MAX = 4,
    XT3_TC_ITEMS = 2,
    TC_CAPTION_GAP = 24,
    TC_FOOTER_GAP = 24,
    TC_CAPTION_TO_SCALE = 8,
    TC_RAIL = 2,
    TC_TICK_SHORT = 10,
    TC_TICK_LONG = 18,
    TC_TICK_ZERO = 26,
    TC_MARKER = 12,
    TC_VALUE_GAP = 23,
    TC_VALUE_BOX = 150,
    TC_LABEL_BOX = 60,
};

/* tone-steps (tone-steps/xp4/tone_steps.c), null without it: an axis's value in half steps given its
 * stock key, and the key, stock or extra, of a value in half steps. */
extern int tone_steps_xpp_current(unsigned int axis, unsigned int key) __attribute__((weak));
extern unsigned int tone_steps_xp4_key(int half) __attribute__((weak));
extern void Focalized_xt3MenuRefresh(void);

volatile struct Focalized_Xt3ToneCurveState Focalized_xt3ToneCurveState;

struct tc_bands {
    float caption_y, caption_size, scale_top, scale_bottom;
};

static int tone_unit(void)
{
    return FOCALIZED_XT3_TONE_UNIT > 1 || tone_steps_xp4_key ? 2 : 1;
}

static int clamp_tone(int v)
{
    const int unit = tone_unit();
    if (v < XT3_TC_MIN * unit) return XT3_TC_MIN * unit;
    if (v > XT3_TC_MAX * unit) return XT3_TC_MAX * unit;
    return v;
}

static unsigned int prop_for(unsigned int movie, unsigned int item)
{
    if (movie) return item ? FOCALIZED_XT3_TONE_SHADOW_MOVIE : FOCALIZED_XT3_TONE_HIGHLIGHT_MOVIE;
    return item ? XT3_TC_SHADOW_PROP : XT3_TC_HIGHLIGHT_PROP;
}

/* The value the camera has: the stock key 0..6 is +4..-2 (0..12 in half steps where the row has half keys). */
static int read_item(unsigned int movie, unsigned int item)
{
    unsigned int key = Focalized_xppSettingGet(prop_for(movie, item));
    const int unit = FOCALIZED_XT3_TONE_UNIT;
    if (tone_steps_xp4_key) return tone_steps_xpp_current(item, key);
    return key > (unsigned int)((XT3_TC_MAX - XT3_TC_MIN) * unit) ? 0 : XT3_TC_MAX * unit - (int)key;
}

static void apply_item(unsigned int item, int value)
{
    volatile struct Focalized_Xt3ToneCurveState *st = &Focalized_xt3ToneCurveState;
    unsigned int key = tone_steps_xp4_key ? tone_steps_xp4_key(value) :
        (unsigned int)(XT3_TC_MAX * FOCALIZED_XT3_TONE_UNIT - value);
    if (Focalized_xppKeyApply(prop_for(st->movie, item), key)) ++st->apply_count;
    st->value[item] = read_item(st->movie, item);
}

static struct tc_bands compute_bands(const struct Focal_Theme *theme, float screen_height)
{
    const float title = (float)theme->title_height;
    const float footer = (float)theme->key_action.height + (float)theme->key_action.bottom;
    const float size = (float)theme->title_page_size;
    struct tc_bands b;
    b.caption_y = title + (float)TC_CAPTION_GAP;
    b.caption_size = size;
    b.scale_top = b.caption_y + size + (float)TC_CAPTION_TO_SCALE;
    b.scale_bottom = screen_height - footer - (float)TC_FOOTER_GAP;
    if (b.scale_bottom < b.scale_top + 40.0f) b.scale_bottom = b.scale_top + 40.0f;
    return b;
}

static float level_y(const struct tc_bands *band, int value)
{
    const int unit = tone_unit();
    float frac = (float)(XT3_TC_MAX * unit - value) / (float)((XT3_TC_MAX - XT3_TC_MIN) * unit);
    return band->scale_top + frac * (band->scale_bottom - band->scale_top);
}

int Focalized_xt3ToneCurveProperty(unsigned int property, unsigned int *item)
{
    if (!FOCALIZED_XT3_TONE_EDITOR) return 0;
    if (property != XT3_TC_HIGHLIGHT_PROP && property != XT3_TC_SHADOW_PROP) return 0;
    *item = property == XT3_TC_SHADOW_PROP;
    return 1;
}

int Focalized_xt3ToneCurveActive(void)
{
    return Focalized_xt3ToneCurveState.open != 0;
}

int Focalized_xt3ToneCurveOpen(unsigned int movie, unsigned int initial_item, const struct xpp_menu_item *row)
{
    volatile struct Focalized_Xt3ToneCurveState *st = &Focalized_xt3ToneCurveState;
    unsigned int item;
    if (!FOCALIZED_XT3_TONE_EDITOR || st->open) return 0;
    st->movie = movie;
    st->item = (unsigned int)(uintptr_t)row;
    for (item = 0; item < XT3_TC_ITEMS; ++item) st->saved[item] = st->value[item] = read_item(movie, item);
    st->selected = initial_item ? 1u : 0u;
    st->open = 1u;
    return 1;
}

void Focalized_xt3ToneCurveClose(int keep)
{
    volatile struct Focalized_Xt3ToneCurveState *st = &Focalized_xt3ToneCurveState;
    unsigned int item;
    if (!st->open) return;
    for (item = 0; !keep && item < XT3_TC_ITEMS; ++item)
        if (st->value[item] != st->saved[item]) apply_item(item, st->saved[item]);
    st->open = 0u;
    Focalized_xt3MenuRefresh(); /* the row shows both values */
    FM_FocalHost_redraw();
    FM_FocalHost_inputSound();
}

void Focalized_xt3ToneCurveMove(unsigned int item)
{
    volatile struct Focalized_Xt3ToneCurveState *st = &Focalized_xt3ToneCurveState;
    unsigned int next = item ? 1u : 0u;
    if (!st->open || st->selected == next) return;
    st->selected = next;
    FM_FocalHost_redraw();
}

void Focalized_xt3ToneCurveStepItem(unsigned int item, int delta)
{
    volatile struct Focalized_Xt3ToneCurveState *st = &Focalized_xt3ToneCurveState;
    int cur, next;
    if (!st->open || !delta) return;
    st->selected = item ? 1u : 0u;
    cur = st->value[st->selected];
    next = clamp_tone(cur + delta);
    if (next == cur) return;
    apply_item(st->selected, next);
    FM_FocalHost_redraw();
}

void Focalized_xt3ToneCurveStep(int delta)
{
    Focalized_xt3ToneCurveStepItem(Focalized_xt3ToneCurveState.selected, delta);
}

int Focalized_xt3ToneCurveEvent(const struct Focal_Event *event)
{
    if (!Focalized_xt3ToneCurveState.open || !event) return 0;
    switch (event->kind) {
    case FOCAL_KEY:
        if (event->key == FOCALIZED_KEY_CAPTURE || event->key == FOCALIZED_KEY_PLAYBACK) {
            Focalized_xt3ToneCurveClose(0);
            return 0;
        }
        return 1;
    case FOCAL_BACK:
        Focalized_xt3ToneCurveClose(0);
        return 1;
    case FOCAL_ACTIVATE:
        Focalized_xt3ToneCurveClose(1);
        return 1;
    case FOCAL_MOVE:
        if (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT)
            Focalized_xt3ToneCurveMove(event->direction == FOCAL_LEFT ? 0u : 1u);
        else if (event->direction == FOCAL_UP || event->direction == FOCAL_DOWN)
            Focalized_xt3ToneCurveStep(event->direction == FOCAL_UP ? 1 : -1);
        return 1;
    case FOCAL_ADJUST:
        if (event->amount) Focalized_xt3ToneCurveStep(event->amount > 0 ? 1 : -1);
        return 1;
    default:
        return 1;
    }
}

static void bar(Clay_ElementId id, float x, float y, float w, float h, Clay_Color ink)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(h)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .backgroundColor = ink,
    }) {}
}

static void words(Clay_ElementId id, float x, float y, float w, float h,
                  const char *text, unsigned short size, Clay_Color ink,
                  Clay_TextAlignment alignment)
{
    Clay_String shown = {.chars = text, .length = (int32_t)strlen(text)};
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(h)},
                   .childAlignment = {.x = alignment == CLAY_TEXT_ALIGN_RIGHT ?
                                          CLAY_ALIGN_X_RIGHT : CLAY_ALIGN_X_CENTER,
                                      .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
    }) {
        CLAY_TEXT(Focal_text(shown.chars, (unsigned int)shown.length),
                  CLAY_TEXT_CONFIG({.fontSize = size, .textColor = ink,
                                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

static void format_tone(char *out, int value)
{
    const int unit = tone_unit();
    if (value > 0) *out++ = '+';
    else if (value < 0) { *out++ = '-'; value = -value; }
    *out++ = (char)('0' + value / unit);
    if (value % unit) { *out++ = '.'; *out++ = '5'; }
    *out = 0;
}

/* The TONE CURVE row's value as stock's own row writes it: "H 0  S 0", "H-0.5  S-0.5" (X-S10 3.11, read on a
 * stock boot): each letter, then the sign or a space, then the number. `out` holds 16 bytes. */
void Focalized_xt3ToneCurveSummary(unsigned int movie, char *out)
{
    unsigned int item;
    for (item = 0; item < XT3_TC_ITEMS; ++item) {
        int value = read_item(movie, item);
        *out++ = item ? 'S' : 'H';
        if (!value) *out++ = ' ';
        format_tone(out, value);
        out += strlen(out);
        if (!item) *out++ = ' ', *out++ = ' ';
    }
}

struct tc_touch_ctx {
    unsigned int item;
    struct tc_bands band;
};

static struct tc_touch_ctx tc_touch[XT3_TC_ITEMS];

static int tc_axis_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct tc_touch_ctx *ctx = context;
    if (!ctx || !Focalized_xt3ToneCurveState.open) return 0;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        const float top = ctx->band.scale_top, bot = ctx->band.scale_bottom;
        const int unit = tone_unit();
        if (gesture->local_y >= top - 24.0f && gesture->local_y <= bot + 24.0f && bot > top) {
            float frac = (gesture->local_y - top) / (bot - top);
            int target = clamp_tone(XT3_TC_MAX * unit -
                                    (int)(frac * (float)((XT3_TC_MAX - XT3_TC_MIN) * unit) + 0.5f));
            if (target != Focalized_xt3ToneCurveState.value[ctx->item]) apply_item(ctx->item, target);
            else Focalized_xt3ToneCurveMove(ctx->item);
        } else {
            Focalized_xt3ToneCurveMove(ctx->item);
        }
        Focalized_xt3ToneCurveState.selected = ctx->item;
        FM_FocalHost_redraw();
        FM_FocalHost_inputSound();
        return 1;
    }
    return 1;
}

static void draw_scale(unsigned int item, int value, int focused, float centre,
                       const struct tc_bands *band, const struct Focal_Theme *theme)
{
    const Clay_Color rail = focused ? theme->text : theme->group.secondary;
    const Clay_Color mark = focused ? theme->accent_red : theme->group.secondary;
    const float value_size = theme->picker.name_size < theme->text_size ?
        (float)theme->picker.name_size : (float)theme->text_size;
    const int unit = tone_unit();
    char text[8];
    int step;

    words(FOCAL_IDI("xt3-tc-name", item), centre - 180.0f, band->caption_y, 360.0f,
          band->caption_size, item ? "SHADOWS" : "HIGHLIGHTS",
          (unsigned short)band->caption_size, mark, CLAY_TEXT_ALIGN_CENTER);
    bar(FOCAL_IDI("xt3-tc-rail", item), centre - TC_RAIL / 2.0f, band->scale_top,
        TC_RAIL, band->scale_bottom - band->scale_top, rail);
    for (step = XT3_TC_MIN * unit; step <= XT3_TC_MAX * unit; ++step) {
        const int whole = step % unit == 0;
        const int half = (!whole ? TC_TICK_SHORT : step == 0 ? TC_TICK_ZERO : TC_TICK_LONG) / 2;
        const unsigned int key = item * 32u + (unsigned int)(step - XT3_TC_MIN * unit);
        float y = level_y(band, step);
        bar(FOCAL_IDI("xt3-tc-tick", key), centre - (float)half, y,
            2.0f * (float)half, whole ? 2.0f : 1.0f, rail);
        if (!whole) continue;
        format_tone(text, step);
        words(FOCAL_IDI("xt3-tc-label", key), centre + (float)half + 6.0f,
              y - (float)theme->popup_tag_size / 2.0f, (float)TC_LABEL_BOX,
              (float)theme->popup_tag_size, text, theme->popup_tag_size, rail,
              CLAY_TEXT_ALIGN_LEFT);
    }
    {
        const float y = level_y(band, value);
        format_tone(text, value);
        bar(FOCAL_IDI("xt3-tc-marker", item), centre - TC_MARKER / 2.0f,
            y - TC_MARKER / 2.0f, TC_MARKER, TC_MARKER, mark);
        words(FOCAL_IDI("xt3-tc-value", item),
              centre - (float)TC_VALUE_GAP - (float)TC_VALUE_BOX, y - value_size / 2.0f,
              (float)TC_VALUE_BOX, value_size, text, (unsigned short)value_size,
              mark, CLAY_TEXT_ALIGN_RIGHT);
    }
}

static void hint_selected(void *context, unsigned int index)
{
    (void)context;
    Focalized_xt3ToneCurveClose(index == 0);
}

static const struct Focal_KeyActionRowDelegate xt3_tc_hint_delegate = {
    .selected = hint_selected,
};

static const struct Focal_FooterHint xt3_tc_hints[2] = {
    {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "SET"},
    {FOCAL_FOOTER_GLYPH_CANCEL, 0, "CANCEL"},
};

void Focalized_xt3ToneCurveScreen(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const volatile struct Focalized_Xt3ToneCurveState *st = &Focalized_xt3ToneCurveState;
    const Clay_ElementId page = FOCAL_ID("xt3-tone-curve");
    const float width = Focal_screenSize().width;
    const float height = Focal_screenSize().height;
    const struct tc_bands band = compute_bands(theme, height);
    unsigned int item;
    if (!st->open) return;

    FOCAL_LAYER(page,
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
        .backgroundColor = {0, 0, 0, 192},
    ) {
        for (item = 0; item < XT3_TC_ITEMS; ++item) FOCAL_KEYED(item) {
            const Clay_ElementId hit_id = FOCAL_IDI("xt3-tc-hit", item);
            tc_touch[item].item = item;
            tc_touch[item].band = band;
            FOCAL_LAYER(hit_id,
                .layout = {.sizing = {CLAY_SIZING_FIXED(width * 0.5f), CLAY_SIZING_GROW(0)}},
                .interactive = true,
            ) {
                if (Focal_hasContext())
                    (void)Focal_Gesture_attach(hit_id.id, FOCAL_GESTURE_TAP, 0,
                                               tc_axis_tap, &tc_touch[item]);
            }
        }
        {
            struct Focal_Row title = {.label = {.utf8 = "TONE CURVE"}};
            CLAY(FOCAL_ID("xt3-tc-title"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIT(0)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {0, 0}, .zIndex = 2},
            }) {
                FOCAL_POPUP_TITLE_BAR(.title = &title, .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
            }
        }
        for (item = 0; item < XT3_TC_ITEMS; ++item)
            draw_scale(item, st->value[item], st->selected == item, width * (item ? 0.75f : 0.25f), &band, theme);
        FOCAL_KEY_ACTION_ROW(
            .hints = xt3_tc_hints, .count = 2,
            .placement = FOCAL_KEY_ACTION_PICKER,
            .anchor = page.id,
            .delegate = &xt3_tc_hint_delegate,
        );
    }
}
