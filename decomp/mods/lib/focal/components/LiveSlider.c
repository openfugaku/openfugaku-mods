/* Stock LCD adjustment geometry over a transparent live-view canvas. */
#include "LiveSlider.h"
#include "KeyActionRow.h"
#include "components_internal.h"
#include "focal_control.h"
#include "x70_glyphs.h"

#include <stdint.h>

struct live_slider_state {
    struct Focal_SliderContent content;
    struct Focal_SliderStyle style;
    void (*request)(void *context, unsigned int operation, int amount);
    void *context;
    unsigned int title_height, touch_width;
};

static void label(const struct Focal_Text *text, unsigned int size,
                  Clay_Color color, unsigned int spacing)
{
    Clay_String value = Focal_modelString(text);
    CLAY_TEXT(Focal_text(value.chars, (unsigned int)value.length),
        CLAY_TEXT_CONFIG({.fontSize = size, .textColor = color,
            .letterSpacing = spacing, .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

static float knob_travel(const struct Focal_SliderStyle *style)
{
    return (float)(style->track_length - style->knob_height);
}

static void on_hint(void *context, unsigned int index);

static void limit(unsigned int index, const struct Focal_SliderStyle *style)
{
    FOCAL_KEYED(index) {
        CLAY(FOCAL_ID("limit"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style->limit_length),
                                  CLAY_SIZING_FIXED(style->limit_width)}},
            .backgroundColor = style->limit,
        }) {
            if (!index) CLAY(FOCAL_ID("plus"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->line_width),
                                      CLAY_SIZING_FIXED(style->limit_length)}},
                .floating = {.attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                              .parent = CLAY_ATTACH_POINT_CENTER_CENTER},
                             .attachTo = CLAY_ATTACH_TO_PARENT},
                .backgroundColor = style->limit,
            }) {}
        }
    }
}

static void slider_content(struct live_slider_state *state)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_SliderStyle *style = &theme->slider;
    const struct Focal_SliderContent *content = &state->content;
    const int range = content->maximum - content->minimum;
    float fraction = range ? (float)(content->current - content->minimum) / (float)range : 0.0f;
    if (fraction < 0.0f) fraction = 0.0f;
    if (fraction > 1.0f) fraction = 1.0f;
    const float travel = (1.0f - fraction) * knob_travel(style);
    struct Focal_Row title = {.label = content->title,
                              .icon_vector = content->title_artwork};
    if (!title.icon_vector) {
        const char *glyph = content->title_icon.utf8;
        title.icon_glyph = x70_utf8_next(&glyph,
                                        glyph + sizeof content->title_icon.utf8);
    }
    CLAY(FOCAL_ID("panel"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .interactive = true,
    }) {
        FOCAL_POPUP_TITLE_BAR(.title = &title,
            .appearance = content->live_image ? FOCAL_TITLE_APPEARANCE_LIVE_SLIDER :
                                               FOCAL_TITLE_APPEARANCE_LIVE);
        CLAY(FOCAL_ID("body"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childGap = style->value_gap},
        }) {
            CLAY(FOCAL_ID("track-space"), {
                .layout = {.padding = {.top = style->track_top}},
            }) {
                CLAY(FOCAL_ID("track"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(style->track_width),
                                          CLAY_SIZING_FIXED(style->track_length)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
                    .interactive = true,
                }) {
                    CLAY(FOCAL_ID("rail"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(style->rail_width),
                                              CLAY_SIZING_GROW(0)},
                                   .padding = {0, 0, style->rail_inset, style->rail_inset},
                                   .childGap = style->limit_gap,
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
                        .backgroundColor = style->rail,
                    }) {
                        limit(0, style);
                        CLAY(FOCAL_ID("line"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(style->line_width),
                                                  CLAY_SIZING_GROW(0)}},
                            .backgroundColor = style->line,
                        }) {}
                        limit(1, style);
                    }
                    CLAY(FOCAL_ID("marker"), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                              CLAY_SIZING_FIXED(style->knob_height)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                     .offset = {.y = travel}},
                        .backgroundColor = style->knob,
                    }) {}
                }
            }
            CLAY(FOCAL_ID("value-area"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                           .padding = {.top = style->value_top}},
            }) {
                CLAY(FOCAL_ID("value-spacer"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(0),
                        travel > 0.0f ? CLAY_SIZING_GROW(0, travel) :
                                        CLAY_SIZING_FIXED(0)}},
                }) {}
                CLAY(FOCAL_ID("value"), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(style->value_width),
                                          CLAY_SIZING_FIXED(style->value_height)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                  .y = CLAY_ALIGN_Y_CENTER}},
                    .backgroundColor = style->value_background,
                }) { label(&content->value, style->value_size, style->value_text, 0); }
            }
        }
        if (content->message.utf8[0]) CLAY(FOCAL_ID("message"), {
            .floating = {.attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                          .parent = CLAY_ATTACH_POINT_CENTER_CENTER},
                         .attachTo = CLAY_ATTACH_TO_PARENT},
        }) { label(&content->message, style->value_size, style->line, 0); }
        CLAY(FOCAL_ID("legend-space"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(0),
                CLAY_SIZING_FIXED(theme->key_action.height + theme->key_action.bottom)}},
        }) {}
        const struct Focal_KeyActionRowDelegate delegate = {
            .selected = on_hint,
        };
        FOCAL_KEY_ACTION_ROW(
            .hints = content->hints,
            .count = 2,
            .placement = FOCAL_KEY_ACTION_BAR,
            .anchor = FOCAL_ID("panel").id,
            .delegate = &delegate,
            .context = state,
        );
    }
}

static void request(struct live_slider_state *state, unsigned int operation,
                    int amount)
{
    if (state->request) state->request(state->context, operation, amount);
}

static void on_step(void *context, int steps, uint8_t dial)
{
    struct live_slider_state *state = context;
    (void)dial;
    request(state, FOCAL_SLIDER_STEP, steps);
}

static void on_accept(void *context)
{
    struct live_slider_state *state = context;
    request(state, state->content.opens ? FOCAL_SLIDER_OPEN : FOCAL_SLIDER_ACCEPT, 0);
}

static void on_move(void *context, int delta)
{
    struct live_slider_state *state = context;
    if (state->content.opens)
        request(state, delta < 0 ? FOCAL_SLIDER_ACCEPT : FOCAL_SLIDER_OPEN, 0);
}

static void on_cancel(void *context)
{
    struct live_slider_state *state = context;
    request(state, FOCAL_SLIDER_CANCEL, 0);
}

static void on_hint(void *context, unsigned int index)
{
    struct live_slider_state *state = context;
    request(state, !index ? FOCAL_SLIDER_ACCEPT :
            state->content.opens ? FOCAL_SLIDER_OPEN : FOCAL_SLIDER_CANCEL, 0);
}

static float track_top(const struct live_slider_state *state)
{
    return (float)(state->title_height + state->style.track_top);
}

static int track_level(const struct live_slider_state *state, float y)
{
    const int range = state->content.maximum - state->content.minimum;
    const int travel = (int)knob_travel(&state->style);
    const int top = (int)track_top(state) + state->style.knob_height / 2;
    if (!travel || !range) return state->content.minimum;
    return state->content.maximum - (((int)y - top) * range + travel / 2) / travel;
}

static int tap(void *context, const struct Focal_Gesture *gesture)
{
    struct live_slider_state *state = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    if (gesture->x < state->touch_width && gesture->y >= track_top(state) &&
        gesture->y <= track_top(state) + state->style.track_length)
        request(state, FOCAL_SLIDER_SET, track_level(state, gesture->y));
    return 1;
}

static int pan(void *context, const struct Focal_Gesture *gesture)
{
    struct live_slider_state *state = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE)
        return gesture->start_x < state->touch_width;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_BEGIN)
        return (gesture->translation_y < 0.0f ? -gesture->translation_y : gesture->translation_y) >=
            (gesture->translation_x < 0.0f ? -gesture->translation_x : gesture->translation_x);
    if (gesture->phase != FOCAL_GESTURE_BEGAN &&
        gesture->phase != FOCAL_GESTURE_CHANGED &&
        gesture->phase != FOCAL_GESTURE_ENDED) return 1;
    request(state, FOCAL_SLIDER_SET, track_level(state, gesture->y));
    return 1;
}

void Focal_LiveSlider(struct Focal_LiveSliderProps props)
{
    FOCAL_COMPONENT(LiveSlider) {
        struct live_slider_state *state = FOCAL_STATE(struct live_slider_state);
        const struct Focal_Theme *theme = Focal_theme();
        if (!state || !props.content || !theme) return;
        state->content = *props.content;
        state->style = theme->slider;
        state->title_height = theme->title_height;
        state->touch_width = theme->slider.touch_width;
        state->request = props.request;
        state->context = props.context;
        const struct Focal_ControlProps control = {
            .on_move = on_move,
            .on_step = on_step,
            .on_accept = on_accept,
            .on_cancel = on_cancel,
            .context = state,
            .dial_steps = 1,
        };
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("control");
        FOCAL_CONTROL(id, &control,
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
            slider_content(state);
            (void)Focal_Gesture_attach(FOCAL_ID("track").id,
                FOCAL_GESTURE_TAP, 0, tap, state);
            (void)Focal_Gesture_attach(FOCAL_ID("track").id,
                FOCAL_GESTURE_PAN, 0, pan, state);
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

static void preview_brightness(void *context, unsigned int operation, int amount)
{
    struct Focal_SliderContent *brightness = context;
    static const char *const labels[] = {"-5", "-4", "-3", "-2", "-1", "0", "+1", "+2", "+3", "+4", "+5"};
    if (operation != FOCAL_SLIDER_SET && operation != FOCAL_SLIDER_STEP) return;
    int target = operation == FOCAL_SLIDER_STEP ? brightness->current + amount : amount;
    if (target < brightness->minimum) target = brightness->minimum;
    if (target > brightness->maximum) target = brightness->maximum;
    brightness->current = target;
    Focal_textSet(&brightness->value, labels[target - brightness->minimum]);
    Focal_invalidateCurrent();
}

FOCAL_PREVIEW("Adjust LCD brightness",
              .description = "Tap or drag the track to change the live LCD brightness value.", .height = 480) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {24, 24, 0, 0}) {
        static struct Focal_SliderContent brightness = {
            .title = {.utf8 = "LCD BRIGHTNESS"}, .value = {.utf8 = "+2"},
            .minimum = -5, .maximum = 5, .current = 2,
            .live_image = 1,
            .hints = {
                {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
                {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL"},
            },
        };
        FOCAL_LIVE_SLIDER(.content = &brightness, .context = &brightness, .request = preview_brightness);
    }
}
#endif
