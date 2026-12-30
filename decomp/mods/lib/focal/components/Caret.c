/* A blinking text caret (Caret.h). Its layer's opacity follows the cycle
 * measured from an iPhone screen recording: on for 520 ms, a 130 ms fade
 * out, off for 220 ms and a 130 ms fade in. */
#include "Caret.h"

#define CYCLE_MS 1000u
#define ON_MS 520u
#define FADE_MS 130u
#define OFF_MS 220u

struct caret_state {
    double started_ms;
    uint32_t rest;
    uint8_t declared, restart;
};

static float opacity_at(uint32_t elapsed)
{
    const uint32_t t = elapsed % CYCLE_MS;
    if (t < ON_MS) return 1.0f;
    if (t < ON_MS + FADE_MS) return 1.0f - (float)(t - ON_MS) / (float)FADE_MS;
    if (t < ON_MS + FADE_MS + OFF_MS) return 0.0f;
    return (float)(t - ON_MS - FADE_MS - OFF_MS) / (float)FADE_MS;
}

/* At each edge of the cycle: hold a plateau, or ask the draw for the fade
 * to the next one. The owner runs again only at the next edge. */
static int blink(void *context, uint16_t layer, double now_ms)
{
    struct caret_state *state = context;
    double elapsed = now_ms - state->started_ms;
    if (elapsed < 0.0) elapsed += 4294967296.0;
    const uint32_t t = (uint32_t)elapsed % CYCLE_MS;
    const double cycle_ms = now_ms - (double)t;
    uint32_t edge;
    if (t < ON_MS || (t >= ON_MS + FADE_MS && t < ON_MS + FADE_MS + OFF_MS)) {
        /* A plateau: nothing changes until its fade. */
        edge = t < ON_MS ? ON_MS : ON_MS + FADE_MS + OFF_MS;
        Focal_animationRemove(layer, 0);
        Focal_setLayerOpacity(layer, opacity_at(t));
    } else {
        const int out = t < ON_MS + FADE_MS;
        const uint32_t from = out ? ON_MS : ON_MS + FADE_MS + OFF_MS;
        struct Focal_Flight flight = {0};
        edge = from + FADE_MS;
        /* Time zero is the fade's start on the cycle, so the draw shows
         * opacity_at's value for its own time. */
        flight.curve = Focal_Curve_timed((float)FADE_MS, FOCAL_EASE_LINEAR);
        flight.value = out ? 1.0f : 0.0f;
        flight.target = out ? 0.0f : 1.0f;
        flight.start_ms = cycle_ms + (double)from;
        flight.flags = FOCAL_FLIGHT_SET_VALUE;
        /* The model holds where the fade ends; with no room for the
         * record it is the next plateau at once. */
        if (Focal_animate(layer, 0, &flight) ||
            Focal_animationBind(layer, 0, Focal_layerId(layer), FOCAL_ANIMATE_OPACITY,
                                0.0f, 1.0f, 0.0f, 1.0f))
            Focal_animationRemove(layer, 0);
        Focal_setLayerOpacity(layer, flight.target);
    }
    Focal_startMotionAt(layer, cycle_ms + (double)edge);
    return 0;
}

static int place(void *context, uint16_t layer, double now_ms)
{
    struct caret_state *state = context;
    if (state->restart) {
        state->restart = 0;
        state->started_ms = now_ms;
        Focal_animationRemove(layer, 0);
        Focal_setLayerOpacity(layer, 1.0f);
    }
    Focal_startMotion(layer);
    return 0;
}

void Focal_Caret(struct Focal_CaretProps props)
{
    FOCAL_COMPONENT(Caret) {
        struct caret_state *state = FOCAL_STATE(struct caret_state);
        if (!state) return;
        if (!state->declared || props.rest != state->rest) {
            state->declared = 1;
            state->rest = props.rest;
            state->restart = 1;
        }
        const Clay_ElementId id = FOCAL_ID("caret");
        FOCAL_LAYER(id, .layout = {.sizing = {CLAY_SIZING_FIXED(props.width),
                                              CLAY_SIZING_FIXED(props.height)}},
                    .backgroundColor = props.color,
                    .cornerRadius = CLAY_CORNER_RADIUS(props.width / 2.0f)) {}
        Focal_own(id.id, 0, blink, place, state);
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Editing a recipe name",
              .description = "The blinking insertion caret sits between two runs of editable text.", .height = 120) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        SDK_PREVIEW_ROW("field", 64, .padding = {16, 16, 0, 0}, .childGap = 2) {
            SDK_PREVIEW_LABEL("Classic");
            FOCAL_CARET("insertion", .color = Focal_theme()->text, .width = 3, .height = 36, .rest = 1);
            SDK_PREVIEW_LABEL(" Chrome");
        }
    }
}
#endif
