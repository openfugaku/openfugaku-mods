#include "Switch.h"
#include "components_internal.h"
#include "focal_components.h"
#include "focal_ui.h"

#include <string.h>

struct switch_state {
    struct Focal_SwitchProps props;
    struct Focal_SwitchStyle style;
};

static Clay_Color alpha(Clay_Color color, float amount)
{
    color.a = (uint8_t)((float)color.a * amount + 0.5f);
    return color;
}

static void read_choice(const struct Focal_SwitchProps *props, uint32_t index,
                       struct Focal_ResolvedArtwork *out)
{
    memset(out, 0, sizeof *out);
    if (props->source && props->source->choice)
        props->source->choice(props->context, props->item, index, out);
    if (out->kind == FOCAL_ARTWORK_CAPTION)
        Focal_Material_textCase(Focal_theme()->material, out->text.utf8);
}

static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct switch_state *state = context;
    const struct Focal_SwitchProps *props = &state->props;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED || props->count < 2) return 1;
    const struct Focal_SwitchStyle *style = &state->style;
    const float left_inset = (float)style->inset + (props->changed ? 10.0f : 0.0f);
    const float inner = props->width - left_inset - (float)style->inset;
    const float segment = (inner - (float)(props->count - 1u) * style->gap) /
        (float)props->count;
    if (segment <= 0.0f) return 1;
    unsigned int chosen = 0;
    float nearest = 1.0e20f;
    for (unsigned int i = 0; i < props->count; ++i) {
        const float center = left_inset + (float)i *
            (segment + style->gap) + segment / 2.0f;
        const float distance = gesture->local_x - center;
        const float magnitude = distance < 0.0f ? -distance : distance;
        if (magnitude < nearest) {
            chosen = i;
            nearest = magnitude;
        }
    }
    if (props->delegate && props->delegate->chosen)
        props->delegate->chosen(props->context, props->item, chosen);
    Focal_relayout(state);
    return 1;
}

void Focal_Switch(struct Focal_SwitchProps props)
{
    FOCAL_COMPONENT(Switch) {
        struct switch_state *state = FOCAL_STATE(struct switch_state);
        if (!state || !props.source || !props.source->choice ||
            props.count < 2 || props.count > Focal_theme()->switch_control.maximum_options ||
            props.width <= 0.0f || props.height <= 0.0f) return;
        if (props.current >= props.count) props.current = props.count - 1u;
        state->props = props;
        const struct Focal_Theme *theme = Focal_theme();
        const struct Focal_SwitchStyle *style = &theme->switch_control;
        state->style = *style;
        const struct Focal_Material track = Focal_Material_surface(theme->material,
            props.focused ? FOCAL_SURFACE_FOCUS : FOCAL_SURFACE_TRACK);
        const struct Focal_Material chosen = Focal_Material_surface(
            theme->material, FOCAL_SURFACE_CHOSEN);
        const Clay_Color chosen_ink = chosen.ink.a ? chosen.ink : theme->text;
        const float option_height = props.height < style->option_height ?
            props.height : style->option_height;
        const Clay_ElementId layer = FOCAL_ID("switch");
        FOCAL_LAYER(layer,
            .layout = {.sizing = {CLAY_SIZING_FIXED(props.width),
                                  CLAY_SIZING_FIXED(props.height)}},
            .interactive = true) {
            CLAY(FOCAL_ID("well"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_LEFT_TO_RIGHT,
                           .padding = {.left = (uint16_t)(style->inset +
                                (props.changed ? 10u : 0u)), .right = style->inset},
                           .childGap = style->gap,
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                FOCAL_MATERIAL_FILL(track), .border = track.edge,
                .cornerRadius = Focal_Material_corners(theme->material,
                                                       style->track_radius),
            }) {
                Focal_Material_lines(track, Focal_Material_corners(
                    theme->material, style->track_radius).topLeft);
                for (unsigned int i = 0; i < props.count; ++i) {
                    struct Focal_ResolvedArtwork label;
                    read_choice(&props, i, &label);
                    const int selected = i == props.current;
                    const Clay_Color ink = selected ? chosen_ink : alpha(theme->text, 153.0f / 255.0f);
                    FOCAL_KEYED(i) CLAY(FOCAL_ID("option"), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                              CLAY_SIZING_FIXED(option_height)},
                                   .padding = {.left = 3, .right = 3},
                                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                      .y = CLAY_ALIGN_Y_CENTER}},
                        .backgroundColor = selected ? chosen.fill : (Clay_Color){0, 0, 0, 0},
                        .cornerRadius = Focal_Material_corners(theme->material,
                                                               style->option_radius),
                    }) {
                        Focal_Artwork((struct Focal_ArtworkProps){
                            .artwork = &label, .height = style->text_size,
                            .color = ink,
                        });
                        if (selected) Focal_Material_lines(chosen,
                            Focal_Material_corners(theme->material,
                                style->option_radius).topLeft);
                    }
                }
            }
            if (props.changed) CLAY(FOCAL_ID("changed"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(6), CLAY_SIZING_FIXED(6)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                                     .parent = CLAY_ATTACH_POINT_LEFT_CENTER},
                    .offset = {.x = 3}},
            }) { FOCAL_CHANGED_DOT(.size = 6); }
        }
        if (!props.inert) (void)Focal_Gesture_attach(layer.id, FOCAL_GESTURE_TAP, 0, tapped, state);
    }
}
