#include "focal_effects_layout.h"
#include "../fluid_kit_internal.h"
#include "../core/FluidMath.h"
#include "focal_ui.h"
#include "focal_components.h"
#include "focal_focus.h"
#include "focal_gesture.h"
#include "focal_scroll_view.h"
#include "GlassInternal.h"

/* Lift keeps the target in the flow and draws its content in a screen-space
 * overlay. The same long-press attachment owns the finger through release. */
#define LIFT_Z 1000
#define LIFT_RULE 9.0f
#define LIFT_MENU_PADDING 6
#define LIFT_MENU_RADIUS 24

struct lift_state {
    struct Focal_FluidLiftProps props;
    struct Focal_FluidMotion motion;
    uint32_t target, overlay, menu, group;
    uint32_t row[FOCAL_FLUID_LIFT_ACTIONS];
    uint32_t restore_layer;
    float press_x, press_y;
    int highlighted;
    unsigned char open, holding, slid, focus_pending, closing, scrolls;
    float menu_scale;
};

static void lift_aim(struct lift_state *state, int open)
{
    const struct Focal_FluidLiftProps *props = &state->props;
    const float goal = open ? 1 : 0;
    const struct Focal_FluidSpring rise = props->spring.duration > 0 ? props->spring : Focal_FluidLiftSpring();
    const struct Focal_FluidSpringSet springs = {
        .shared = open ? rise : (struct Focal_FluidSpring){.duration = 0.32f},
    };
    if (open) {
        state->restore_layer = Focal_focusedLayer();
        state->focus_pending = 1;
        state->closing = 0;
    } else {
        if (!Focal_focusEnter(state->restore_layer) &&
            (Focal_focusedLayer() == state->group || Focal_focusedLayer() == state->overlay))
            Focal_focus(state->target, state->target);
        state->focus_pending = state->holding = state->slid = 0;
        state->closing = state->open;
    }
    state->open = open != 0;
    /* The overlay is laid out from the progress, so the owner follows it. */
    Focal_FluidMotion_attach(&state->motion, state->target, 0, 1);
    if (props->immediate || !state->motion.count) {
        Focal_FluidMotion_init(&state->motion, &goal, 1, &springs, 0.002f, 0, state);
    } else {
        Focal_FluidMotion_to(&state->motion, &goal, &springs, Focal_nowMs());
    }
}

static void lift_highlight(struct lift_state *state, int index)
{
    if (state->highlighted == index) return;
    state->highlighted = index;
    if (state->props.on_highlight) state->props.on_highlight(state->props.context, index);
    Focal_relayout(state);
}

static void lift_request(struct lift_state *state, int open)
{
    if (state->open == open) return;
    lift_aim(state, open);
    if (!open) lift_highlight(state, -1);
    if (state->props.on_open_change)
        state->props.on_open_change(state->props.context, open);
    Focal_relayout(state);
}

static int lift_itemAt(const struct lift_state *state, float x, float y)
{
    Clay_BoundingBox menu;
    if (!state->props.count || !Focal_Layer_bounds(state->menu, &menu) ||
        x < menu.x || x >= menu.x + menu.width || y < menu.y || y >= menu.y + menu.height)
        return -1;
    for (unsigned int i = 0; i < state->props.count; ++i) {
        Clay_BoundingBox row;
        if (state->props.actions[i].disabled || !Focal_Layer_bounds(state->row[i], &row)) continue;
        if (x >= row.x && x < row.x + row.width && y >= row.y && y < row.y + row.height)
            return (int)i;
    }
    return -1;
}

static int lift_member(const struct lift_state *state, uint32_t id)
{
    for (unsigned int i = 0; id && i < state->props.count; ++i)
        if (state->row[i] == id && !state->props.actions[i].disabled) return (int)i;
    return -1;
}

static void lift_select(struct lift_state *state, int index)
{
    if (!state->open || index < 0) return;
    if (state->props.on_select && !state->props.on_select(state->props.context, (unsigned int)index))
        return;
    lift_request(state, 0);
}

static void lift_focus_select(void *context, uint32_t id)
{
    struct lift_state *state = context;
    lift_select(state, lift_member(state, id));
}

static void lift_focus_changed(void *context, uint32_t id)
{
    struct lift_state *state = context;
    if (!state->holding && state->open) lift_highlight(state, lift_member(state, id));
}

static int lift_press(void *context, const struct Focal_Gesture *gesture)
{
    struct lift_state *state = context;
    switch (gesture->phase) {
    case FOCAL_GESTURE_SHOULD_RECEIVE:
        return !state->open;
    case FOCAL_GESTURE_BEGAN:
        state->holding = 1;
        state->slid = 0;
        state->press_x = gesture->x;
        state->press_y = gesture->y;
        lift_request(state, 1);
        return 1;
    case FOCAL_GESTURE_CHANGED:
    case FOCAL_GESTURE_ENDED: {
        if (!state->holding || !state->open) return 0;
        const float dx = gesture->x - state->press_x, dy = gesture->y - state->press_y;
        if (dx * dx + dy * dy > 16) state->slid = 1;
        const int row = state->slid ? lift_itemAt(state, gesture->x, gesture->y) : -1;
        if (gesture->phase == FOCAL_GESTURE_CHANGED) lift_highlight(state, row);
        else {
            state->holding = 0;
            if (row >= 0) lift_select(state, row);
            else lift_highlight(state, -1);
        }
        return 1;
    }
    case FOCAL_GESTURE_CANCELED:
        state->holding = 0;
        lift_highlight(state, -1);
        return 1;
    default: return 0;
    }
}

static int lift_dismiss_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct lift_state *state = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return state->open;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 0;
    lift_request(state, 0);
    return 1;
}

static int lift_hover(void *context, const struct Focal_Gesture *gesture)
{
    struct lift_state *state = context;
    if (!state->open || state->holding) return 0;
    lift_highlight(state, gesture->phase == FOCAL_GESTURE_ENDED ? -1 :
        lift_itemAt(state, gesture->x, gesture->y));
    return 1;
}

static int lift_activate(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct lift_state *state = context;
    (void)layer;
    if (event->kind != FOCAL_ACTIVATE || state->open) return 0;
    lift_request(state, 1);
    return 1;
}

static int lift_back(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct lift_state *state = context;
    (void)layer;
    if (event->kind != FOCAL_BACK || !state->open) return 0;
    lift_request(state, 0);
    return 1;
}

static int lift_move(void *context, uint16_t layer, double now_ms)
{
    struct lift_state *state = context;
    (void)layer;
    const int moving = Focal_FluidMotion_follow(&state->motion, now_ms);
    Focal_relayout(state);
    return moving;
}

static void opacity(uint32_t id, float amount)
{
    const uint16_t index = Focal_Layer_index(id);
    if (index != FOCAL_LAYER_NONE) Focal_setLayerOpacity(index, amount);
}

static int lift_place(void *context, uint16_t layer, double now_ms)
{
    struct lift_state *state = context;
    (void)now_ms;
    const float progress = fluid_max(0, fluid_min(1, state->motion.channels[0].position));
    opacity(state->target, state->open || progress > 0 ? 0 : 1);
    /* While the progress flies the draw writes the menu's opacity from it,
     * and the menu's layer holds where it ends. */
    if (Focal_FluidMotion_bind(&state->motion, 0, state->menu, FOCAL_ANIMATE_OPACITY,
                               0.0f, 1.0f, 0.0f, 1.0f) == 0)
        opacity(state->menu, fluid_max(0, fluid_min(1, state->motion.channels[0].goal)));
    else opacity(state->menu, progress);
    const uint16_t menu = Focal_Layer_index(state->menu);
    if (menu != FOCAL_LAYER_NONE) Focal_setLayerScale(menu, state->menu_scale, state->menu_scale);
    if (state->focus_pending && state->open && Focal_Layer_index(state->overlay) != FOCAL_LAYER_NONE) {
        state->focus_pending = 0;
        if (!Focal_focusEnter(state->group)) Focal_focus(state->overlay, state->overlay);
        if (state->props.on_open) state->props.on_open(state->props.context);
    }
    if (state->closing && !state->motion.moving) {
        state->closing = 0;
        if (state->props.on_close) state->props.on_close(state->props.context);
    }
    if (state->motion.moving) Focal_startMotion(layer);
    return 0;
}

static void lift_draw_target(const struct lift_state *state, int preview)
{
    if (preview && state->props.draw_preview) state->props.draw_preview(state->props.context);
    else if (state->props.draw_target) state->props.draw_target(state->props.context);
}

static void lift_rule(unsigned int i)
{
    CLAY(FOCAL_IDI("divider", i), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(LIFT_RULE)},
                   .padding = {.left = 14, .right = 14}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        CLAY(FOCAL_IDI("rule", i), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
            .backgroundColor = {255, 255, 255, 55},
        }) {}
    }
}

static void lift_item(struct lift_state *state, unsigned int i, int reaction)
{
    const struct Focal_FluidLiftAction *item = &state->props.actions[i];
    const unsigned short height = state->props.row_height;
    const Clay_ElementId row = FOCAL_IDI("choice", i);
    const Clay_Color color = item->disabled ? (Clay_Color){155, 157, 163, 255} :
        item->destructive ? (Clay_Color){255, 120, 115, 255} : (Clay_Color){245, 247, 255, 255};
    state->row[i] = row.id;
    FOCAL_LAYER(row,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)},
            .padding = CLAY_PADDING_ALL(3)},
        .interactive = state->open, .focusable = state->open && !item->disabled) {
        CLAY(FOCAL_IDI("highlight", i), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .padding = {.left = reaction ? 0 : 12, .right = reaction ? 0 : 12},
                .childAlignment = {.x = reaction ? CLAY_ALIGN_X_CENTER : CLAY_ALIGN_X_LEFT,
                                   .y = CLAY_ALIGN_Y_CENTER}},
            .cornerRadius = CLAY_CORNER_RADIUS((height - 6) * 0.5f),
            .backgroundColor = state->highlighted == (int)i ?
                (Clay_Color){255, 255, 255, 52} : (Clay_Color){0},
        }) {
            if (state->props.draw_action) {
                FOCAL_KEYED(i + 1) state->props.draw_action(state->props.context, i, state->highlighted == (int)i);
            } else {
                CLAY_TEXT(Focal_Fluid_text(item->label), CLAY_TEXT_CONFIG({
                    .fontSize = reaction ? 14 : 16, .textColor = color,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}

static void lift_choices(struct lift_state *state, Clay_ElementId group)
{
    const struct Focal_FluidLiftProps *props = &state->props;
    const struct Focal_FocusGroupProps focus = {
        .on_focus = lift_focus_changed, .on_select = lift_focus_select,
        .context = state, .wraps = 1,
    };
    FOCAL_FOCUS_GROUP(group, &focus, .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
        .layoutDirection = CLAY_TOP_TO_BOTTOM) {
        if (props->leading_actions) {
            CLAY(FOCAL_ID("reaction row"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(props->row_height)}},
            }) {
                for (unsigned int i = 0; i < props->leading_actions; ++i) lift_item(state, i, 1);
            }
        }
        for (unsigned int i = props->leading_actions; i < props->count; ++i) {
            if (props->actions[i].separator_before) lift_rule(i);
            lift_item(state, i, 0);
        }
    }
}

static void lift_menu_content(struct lift_state *state, Clay_ElementId group, float height)
{
    if (!state->scrolls) {
        lift_choices(state, group);
        return;
    }
    static const struct Focal_ScrollViewStyle style = {
        .indicator_width = 3, .indicator_inset = 4, .indicator_min_length = 14,
        .indicator_color = {255, 255, 255, 96}, .focus_margin = 3,
    };
    FOCAL_SCROLL_VIEW(FOCAL_ID("action scroll"), &style,
        .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}) {
        lift_choices(state, group);
    }
}

static void lift_menu(struct lift_state *state, Clay_ElementId menu, Clay_ElementId group,
                      struct Focal_FluidLiftBox box)
{
    const struct Focal_FluidLiftProps *props = &state->props;
    const Clay_Color matte = props->menu.a ? props->menu : (Clay_Color){29, 32, 40, 255};
    FOCAL_LAYER(menu,
        .layout = {.sizing = {CLAY_SIZING_FIXED(box.width), CLAY_SIZING_FIXED(box.height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {box.x, box.y}, .zIndex = LIFT_Z + 2},
        .backgroundColor = props->glass_menu ? (Clay_Color){0} : matte,
        .cornerRadius = CLAY_CORNER_RADIUS(props->glass_menu && Focal__FluidGlass_isFlat() ? 0 : LIFT_MENU_RADIUS),
        .clip = {.horizontal = true, .vertical = true}, .interactive = state->open) {
        if (props->glass_menu) {
            FOCAL_FLUID_GLASS("material", .width = (unsigned short)box.width,
                .height = (unsigned short)box.height, .radius = LIFT_MENU_RADIUS, .dark = 1) {}
        }
        /* The glass's shading has its own layout. Keep the actions at the
         * menu's insets regardless of the material and its quality. */
        const float height = fluid_max(1, box.height - 2 * LIFT_MENU_PADDING);
        CLAY(FOCAL_ID("menu content"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(fluid_max(1, box.width - 2 * LIFT_MENU_PADDING)),
                                 CLAY_SIZING_FIXED(height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                .offset = {LIFT_MENU_PADDING, LIFT_MENU_PADDING}, .zIndex = LIFT_Z + 3,
                .pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH},
        }) {
            lift_menu_content(state, group, height);
        }
    }
    Focal_Gesture_attach(menu.id, FOCAL_GESTURE_HOVER, 0, lift_hover, state);
}

static void lift_overlay(struct lift_state *state, Clay_ElementId overlay, Clay_ElementId scrim,
                         Clay_ElementId menu, Clay_ElementId group)
{
    const struct Focal_FluidLiftProps *props = &state->props;
    const Clay_Dimensions screen = Focal_screenSize();
    Clay_BoundingBox bounds = {
        (screen.width - props->width) * 0.5f, (screen.height - props->height) * 0.5f,
        props->width, props->height,
    };
    (void)Focal_Layer_bounds(state->target, &bounds);
    const struct Focal_FluidLiftBox target = {bounds.x, bounds.y, bounds.width, bounds.height};
    float menu_height = (props->count - props->leading_actions + (props->leading_actions != 0)) *
        props->row_height;
    for (unsigned int i = props->leading_actions; i < props->count; ++i)
        if (props->actions[i].separator_before) menu_height += LIFT_RULE;
    if (menu_height > 0) menu_height += 2 * LIFT_MENU_PADDING;
    const float scale = props->scale > 0 ? props->scale : FOCAL_FLUID_LIFT_SCALE;
    const float width = props->draw_preview && props->preview_width ? props->preview_width : target.width * scale;
    const float height = props->draw_preview && props->preview_height ? props->preview_height : target.height * scale;
    const struct Focal_FluidLiftLayout end = Focal_FluidLiftPlace(target, width, height,
        props->menu_width, menu_height, screen.width, screen.height, props->placement);
    const float p = fluid_max(0, fluid_min(1.08f, state->motion.channels[0].position));
    const struct Focal_FluidLiftBox copy = {
        target.x + p * (end.preview.x - target.x), target.y + p * (end.preview.y - target.y),
        target.width + p * (end.preview.width - target.width),
        target.height + p * (end.preview.height - target.height),
    };
    Clay_Color dim = props->dim.a ? props->dim :
        (Clay_Color){0, 0, 0, FOCAL_FLUID_LIFT_DIM * 255};
    const float progress = fluid_min(1, p);
    dim.a *= progress;
    const struct Focal_MaterialOptions material = Focal__FluidGlass_material();
    const int backdrop_enabled = material.look != FOCAL_MATERIAL_FUJIMOD &&
        !(material.disabled_glass_effects & FOCAL_GLASS_BACKDROP);
    const float blur = props->blur > 0 ? props->blur : FOCAL_FLUID_LIFT_BLUR;
    void *backdrop = progress > 0 && !props->no_blur && backdrop_enabled ?
        Focal_Effects_backdrop(dim, (Clay_CornerRadius){0}, blur * progress, 1,
                                  Focal__FluidGlass_quality(), 0, 0) : 0;
    state->scrolls = end.menu_scrolls;
    state->menu_scale = 0.6f + 0.4f * p;
    struct Focal_FluidLiftBox menu_box = end.menu;
    const float anchor_x = fluid_max(0, fluid_min(menu_box.width, end.preview.x + end.preview.width * 0.5f - menu_box.x));
    const float anchor_y = menu_box.y < end.preview.y ? menu_box.height : 0;
    menu_box.x += (anchor_x - menu_box.width * 0.5f) * (1 - state->menu_scale);
    menu_box.y += (anchor_y - menu_box.height * 0.5f) * (1 - state->menu_scale);
    FOCAL_LAYER(overlay,
        .layout = {.sizing = {CLAY_SIZING_FIXED(screen.width), CLAY_SIZING_FIXED(screen.height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_ROOT, .zIndex = LIFT_Z},
        .interactive = state->open) {
        FOCAL_LAYER(scrim,
            .layout = {.sizing = {CLAY_SIZING_FIXED(screen.width), CLAY_SIZING_FIXED(screen.height)}},
            .backgroundColor = backdrop ? (Clay_Color){0} : dim,
            .custom = {.customData = backdrop}, .interactive = state->open) {}
        FOCAL_LAYER(FOCAL_ID("lifted"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(copy.width), CLAY_SIZING_FIXED(copy.height)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {copy.x, copy.y}, .zIndex = LIFT_Z + 1},
            .backgroundColor = props->card, .cornerRadius = CLAY_CORNER_RADIUS(props->radius),
            .interactive = state->open) {
            FOCAL_KEYED("overlay copy") lift_draw_target(state, 1);
        }
        if (props->count && menu_box.height > 0) lift_menu(state, menu, group, menu_box);
    }
    Focal_Gesture_attach(scrim.id, FOCAL_GESTURE_TAP, 0, lift_dismiss_tap, state);
    Focal_own(overlay.id, lift_back, 0, 0, state);
}

void Focal_FluidLift(struct Focal_FluidLiftProps props)
{
    FOCAL_COMPONENT(FluidLift) {
        struct lift_state *state = FOCAL_STATE(struct lift_state);
        if (!state) return;
        const Clay_ElementId target = FOCAL_ID("lift target");
        const Clay_ElementId overlay = FOCAL_ID("lift overlay");
        const Clay_ElementId scrim = FOCAL_ID("lift scrim");
        const Clay_ElementId menu = FOCAL_ID("lift menu");
        const Clay_ElementId group = FOCAL_ID("lift choices");
        if (!props.width) props.width = 160;
        if (!props.height) props.height = 96;
        if (!props.menu_width) props.menu_width = 200;
        if (props.row_height < 8) props.row_height = FOCAL_FLUID_LIFT_ROW_HEIGHT;
        if (!props.radius) props.radius = FOCAL_FLUID_LIFT_RADIUS;
        if (!props.actions) props.count = 0;
        if (props.count > FOCAL_FLUID_LIFT_ACTIONS) props.count = FOCAL_FLUID_LIFT_ACTIONS;
        if (props.leading_actions > props.count) props.leading_actions = props.count;
        state->props = props;
        state->target = target.id;
        state->overlay = overlay.id;
        state->menu = menu.id;
        state->group = group.id;
        if (!state->motion.count) {
            state->highlighted = -1;
            lift_aim(state, props.opened != 0);
        } else if (props.controlled && state->open != (props.opened != 0)) {
            lift_aim(state, props.opened != 0);
            if (!state->open) lift_highlight(state, -1);
        }

        FOCAL_LAYER(target,
            .layout = {.sizing = {CLAY_SIZING_FIXED(props.width), CLAY_SIZING_FIXED(props.height)}},
            .backgroundColor = props.card, .cornerRadius = CLAY_CORNER_RADIUS(props.radius),
            .interactive = true, .focusable = true) {
            FOCAL_KEYED("original") lift_draw_target(state, 0);
        }
        if (state->open || state->motion.channels[0].position > 0)
            lift_overlay(state, overlay, scrim, menu, group);
        /* Motion lays out: the lifted copy, dim and menu box are laid out from the motion; V3c follow-up. */
        // NOLINTNEXTLINE(custom-focal-motion-relayout)
        Focal_own(target.id, lift_activate, lift_move, lift_place, state);
        const uint16_t press = Focal_Gesture_attach(target.id, FOCAL_GESTURE_LONG_PRESS, 0, lift_press, state);
        Focal_Gesture_minimumDuration(press, props.delay_ms ? props.delay_ms : FOCAL_FLUID_LIFT_DELAY);
    }
}
