#include "ShiftMap.h"
#include "components_internal.h"
#include "focal_control.h"
#include "focal_presentation.h"

#include <string.h>

enum {
    SCREEN_WIDTH = 720, SCREEN_HEIGHT = 480, MARGIN = 8,
    MAP_WIDTH = 338, MAP_HEIGHT = 300, STEPS = 19, DOT = 4, POINT = 16,
    CAPTION = 30, CAPTION_TEXT = 24, PADDING = 10,
};

struct shift_map {
    struct Focal_ShiftMapProps props;
    uint32_t map_id;
};

static float across(void) { return (float)MAP_WIDTH / STEPS; }
static float down(void) { return (float)MAP_HEIGHT / STEPS; }

static int clamp9(int value) { return value < -9 ? -9 : value > 9 ? 9 : value; }

static void step_by(const struct shift_map *map, int red, int blue)
{
    if (map->props.delegate && map->props.delegate->step)
        map->props.delegate->step(map->props.context, red, blue);
}

static void move(void *context, int delta)
{
    step_by(context, delta, 0);
}

static void step(void *context, int steps, uint8_t dial)
{
    if (!dial) step_by(context, 0, steps);
}

static void keep(void *context)
{
    const struct shift_map *map = context;
    if (map->props.presented && map->props.delegate && map->props.delegate->keep)
        map->props.delegate->keep(map->props.context);
}

static void dismiss(void *context)
{
    const struct shift_map *map = context;
    if (map->props.delegate && map->props.delegate->dismiss)
        map->props.delegate->dismiss(map->props.context);
}

static void dismissed(void *context)
{
    const struct shift_map *map = context;
    if (map->props.delegate && map->props.delegate->dismissed)
        map->props.delegate->dismissed(map->props.context);
}

static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct shift_map *map = context;
    Clay_BoundingBox box;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    if (!Focal_Layer_bounds(map->map_id, &box)) return 1;
    const int red = (int)((gesture->x - box.x) / across()) - 9;
    const int blue = 9 - (int)((gesture->y - box.y) / down());
    if (map->props.delegate && map->props.delegate->set)
        map->props.delegate->set(map->props.context, clamp9(red), clamp9(blue));
    return 1;
}

static uint8_t mixed(uint8_t from, uint8_t to, float t)
{
    return (uint8_t)((float)from + ((float)to - (float)from) * t + 0.5f);
}

static Clay_Color dot_color(int red, int blue)
{
    const float side = (float)(red < 0 ? -red : red) / 9.0f;
    const float tone = (float)(blue < 0 ? -blue : blue) / 12.0f;
    const uint8_t toward[2][3] = {{40, 220, 40}, {235, 40, 70}};
    const uint8_t sky[2][3] = {{240, 215, 0}, {40, 110, 255}};
    uint8_t rgb[3];
    for (int i = 0; i < 3; ++i) {
        rgb[i] = mixed(255, toward[red >= 0][i], side);
        rgb[i] = mixed(rgb[i], sky[blue > 0][i], tone);
    }
    return (Clay_Color){rgb[0], rgb[1], rgb[2], 255};
}

struct dots_props { uint8_t steps; };

/* The dots and the axes, which no value changes: a layer laid out once. */
static void dots(struct dots_props props)
{
    const Clay_Color axis = {255, 255, 255, 217};
    (void)props;
    CLAY(FOCAL_ID("field"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(MAP_WIDTH), CLAY_SIZING_FIXED(MAP_HEIGHT)}},
    }) {
        for (int blue = 9; blue >= -9; --blue)
            for (int red = -9; red <= 9; ++red) {
                const float x = (float)(red + 9) * across() + across() / 2 - DOT / 2;
                const float y = (float)(9 - blue) * down() + down() / 2 - DOT / 2;
                CLAY(FOCAL_IDI("dot", (uint32_t)((blue + 9) * STEPS + red + 9)), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(DOT), CLAY_SIZING_FIXED(DOT)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
                    .backgroundColor = dot_color(red, blue),
                }) {}
            }
        CLAY(FOCAL_ID("vertical axis"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(2), CLAY_SIZING_FIXED(MAP_HEIGHT)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {MAP_WIDTH / 2 - 1, 0}, .zIndex = 1},
            .backgroundColor = axis,
        }) {}
        CLAY(FOCAL_ID("horizontal axis"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(MAP_WIDTH), CLAY_SIZING_FIXED(2)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {0, MAP_HEIGHT / 2 - 1}, .zIndex = 1},
            .backgroundColor = axis,
        }) {}
    }
}
FOCAL_MEMOIZABLE(dots, struct dots_props)

struct chart_props { int8_t red, blue; };

/* The map in a layer of its own: the point over the dots. */
static void chart(struct chart_props props)
{
    const struct dots_props field = {STEPS};
    const float x = (float)(props.red + 9) * across() + across() / 2 - POINT / 2;
    const float y = (float)(9 - props.blue) * down() + down() / 2 - POINT / 2;
    CLAY(FOCAL_ID("chart"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(MAP_WIDTH), CLAY_SIZING_FIXED(MAP_HEIGHT)}},
    }) {
        FOCAL_LAYER_MEMO(FOCAL_ID("dots"), dots, &field,
            .layout = {.sizing = {CLAY_SIZING_FIXED(MAP_WIDTH), CLAY_SIZING_FIXED(MAP_HEIGHT)}});
        CLAY(FOCAL_ID("point"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(POINT), CLAY_SIZING_FIXED(POINT)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}, .zIndex = 1},
            .border = {.color = Focal_theme()->text, .width = CLAY_BORDER_OUTSIDE(2)},
        }) {}
    }
}
FOCAL_MEMOIZABLE(chart, struct chart_props)

static void line(const char *label, int value, char *out)
{
    unsigned int at = 0;
    const unsigned int magnitude = (unsigned int)(value < 0 ? -value : value);
    while (*label) out[at++] = *label++;
    out[at++] = ' ';
    if (value > 0) out[at++] = '+';
    else if (value < 0) out[at++] = '-';
    out[at++] = (char)('0' + magnitude);
    out[at] = 0;
}

static void map_view(struct shift_map *map)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_ElementId id = FOCAL_ID("map");
    map->map_id = id.id;
    const struct chart_props point = {(int8_t)map->props.red, (int8_t)map->props.blue};
    FOCAL_LAYER_MEMO(id, chart, &point,
        .layout = {.sizing = {CLAY_SIZING_FIXED(MAP_WIDTH), CLAY_SIZING_FIXED(MAP_HEIGHT)}});
    (void)Focal_Gesture_attach(id.id, FOCAL_GESTURE_TAP, 0, tapped, map);
    char caption[32];
    line("R", map->props.red, caption);
    const unsigned int red_length = strlen(caption);
    caption[red_length] = ' ';
    caption[red_length + 1] = ' ';
    line("B", map->props.blue, caption + red_length + 2);
    CLAY(FOCAL_ID("caption"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(CAPTION)},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        const Clay_String text = Focal_text(caption, strlen(caption));
        CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = CAPTION_TEXT, .textColor = theme->text,
                                          .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

void Focal_ShiftMap(struct Focal_ShiftMapProps props)
{
    FOCAL_COMPONENT(ShiftMap) {
        struct shift_map *map = FOCAL_STATE(struct shift_map);
        const struct Focal_Theme *theme = Focal_theme();
        if (!map || !theme) return;
        map->props = props;
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("shift");
        const Clay_ElementId control = FOCAL_ID("control");
        const struct Focal_ControlProps input = {.on_move = move, .on_step = step,
            .on_accept = keep, .on_cancel = dismiss, .context = map};
        const float width = MAP_WIDTH + 2 * PADDING + 2;
        const float height = PADDING + MAP_HEIGHT + CAPTION + 2 + 2;
        const struct Focal_PopupPanel popup = Focal__popupPanel((struct Focal_PopupPanelRequest){
            .theme = theme, .anchor = props.anchor, .left = props.left,
            .width = width, .height = height, .presented = props.presented,
            .focus_id = control.id,
            .on_dismiss = dismiss, .on_dismissed = dismissed, .context = map});
        if (Focal_Presentation_open(id, &popup.style, &popup.presentation)) {
            FOCAL_CONTROL(control, &input, .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                CLAY(FOCAL_ID("sheet"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .layoutDirection = CLAY_TOP_TO_BOTTOM,
                               .padding = {PADDING + 1, PADDING + 1, PADDING + 1, 1},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
                    FOCAL_MATERIAL_FILL(popup.material), .border = popup.material.edge,
                    .cornerRadius = popup.corners,
                }) {
                    map_view(map);
                }
            }
            Focal_Presentation_close();
        }
    }
}
