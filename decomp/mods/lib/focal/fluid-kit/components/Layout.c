#include "focal_effects_filters.h"
#include "../fluid_kit_internal.h"
#include "../core/FluidMath.h"
#include "../core/LayoutMotion.h"
#include "GlassInternal.h"
#include "fm_focal_host.h"
#include "focal_ui.h"

struct layout_item {
    uint32_t key, frame, body;
    float width, height;
    unsigned char fit, measured;
};

struct fluid_layout {
    struct Focal_FluidLayoutMotion motion;
    struct layout_item items[FOCAL_FLUID_LAYOUT_ITEMS];
    unsigned char fit_track[FOCAL_FLUID_LAYOUT_ITEMS * 2];
    uint32_t scope, glass_group;
    unsigned int count, columns;
    float column_width, gutter;
    void (*on_start)(void *context);
    void (*on_rest)(void *context);
    void *context;
    unsigned char measured, active;
};

static struct layout_item *layout_find(struct layout_item *items, unsigned int count, uint32_t key)
{
    for (unsigned int i = 0; i < count; ++i)
        if (items[i].key == key) return &items[i];
    return 0;
}

static int layout_collect(struct fluid_layout *state, const struct Focal_FluidLayoutProps *props)
{
    struct layout_item items[FOCAL_FLUID_LAYOUT_ITEMS];
    unsigned int count = 0;
    int needs_measure = 0;
    for (unsigned int i = 0; props->items && i < props->count && i < FOCAL_FLUID_LAYOUT_ITEMS; ++i) {
        const struct Focal_FluidLayoutItem item = props->items[i];
        if (!item.key || layout_find(items, count, item.key)) continue;
        struct layout_item next = {
            .key = item.key, .height = item.height ? item.height : props->row_height,
            .width = props->horizontal && item.width ? item.width : props->width,
        };
        if (!next.height) {
            next.fit = 1;
            const struct layout_item *old = layout_find(state->items, state->count, item.key);
            if (old && old->fit) {
                next.height = old->height;
                next.measured = old->measured;
            } else {
                for (unsigned int j = 0; j < sizeof state->fit_track; ++j) {
                    const struct Focal_FluidLayoutTrack *track = &state->motion.tracks[j];
                    if (track->key == item.key && !track->present && state->fit_track[j]) {
                        next.height = track->motion.channels[LAYOUT_HEIGHT].goal;
                        break;
                    }
                }
            }
            needs_measure = 1;
        }
        items[count++] = next;
    }
    for (unsigned int i = 0; i < count; ++i) state->items[i] = items[i];
    state->count = count;
    state->columns = (unsigned int)fluid_max(1, fluid_min(props->columns, FOCAL_FLUID_LAYOUT_ITEMS));
    const float width = fluid_max(props->width, state->columns);
    state->gutter = state->columns > 1 ?
        fluid_min(props->gap, (width - state->columns) / (state->columns - 1)) : 0;
    state->column_width = (width - (state->columns - 1) * state->gutter) / state->columns;
    if (!props->horizontal)
        for (unsigned int i = 0; i < count; ++i) state->items[i].width = state->column_width;
    return needs_measure;
}

static void layout_targets(const struct fluid_layout *state,
                           struct Focal_FluidLayoutTarget *targets,
                           const struct Focal_FluidLayoutProps *props)
{
    float x = 0, y = 0, line_height = 0;
    for (unsigned int i = 0; i < state->count; ++i) {
        const unsigned int column = i % state->columns;
        const struct layout_item *item = &state->items[i];
        if (!props->horizontal) {
            if (i && !column) {
                y += line_height + props->gap;
                line_height = 0;
            }
            x = column * (state->column_width + state->gutter);
        }
        targets[i] = (struct Focal_FluidLayoutTarget){
            item->key, x, y, item->width, item->height,
        };
        x += item->width + props->gap;
        line_height = fluid_max(line_height, item->height);
    }
}

/* Items are laid out at their goal boxes. Motion only sets each item's frame,
 * opacity, scale and blur; a fit item's frame clips its natural body, so a
 * changing height reveals or hides it. */
static void layout_show(const struct fluid_layout *state)
{
    for (unsigned int i = 0; i < sizeof state->motion.tracks / sizeof *state->motion.tracks; ++i) {
        const struct Focal_FluidLayoutTrack *track = &state->motion.tracks[i];
        if (!track->key) continue;
        const Clay_ElementId frame = Focal_idIndexed(state->scope, CLAY_STRING("item"), track->key);
        const uint16_t child = Focal_Layer_index(frame.id);
        if (child == FOCAL_LAYER_NONE) continue;
        const struct Focal_FluidLayoutAppearance shown = Focal_FluidLayoutTrack_appearance(track);
        const float scale = fluid_max(0.01f, shown.scale);
        Focal_setLayerFrame(child, shown.x, shown.y,
                            fluid_max(1, track->motion.channels[LAYOUT_WIDTH].position),
                            fluid_max(1, track->motion.channels[LAYOUT_HEIGHT].position));
        Focal_setLayerOpacity(child, fluid_max(0, fluid_min(shown.opacity, 1)));
        Focal_setLayerScale(child, scale, scale);
        Focal_Effects_foregroundBlur(Focal_layerTree(), Focal_layerId(child), shown.blur);
    }
    /* The items' panes moved: the group they merge into follows them. */
    if (state->glass_group) Focal_setNeedsPlace(Focal_Layer_index(state->glass_group));
}

/* A departing item finished leaving: lay the layout out without it. */
static int layout_released(void *context)
{
    Focal_relayout(context);
    return 0;
}

static int layout_move(void *context, uint16_t layer, double now_ms)
{
    struct fluid_layout *state = context;
    (void)layer;
    if (state->motion.moving && !state->active) {
        state->active = 1;
        if (state->on_start) state->on_start(state->context);
    }
    uint32_t keys[sizeof state->motion.tracks / sizeof *state->motion.tracks];
    for (unsigned int i = 0; i < sizeof keys / sizeof *keys; ++i) keys[i] = state->motion.tracks[i].key;
    const int moving = Focal_FluidLayoutMotion_follow(&state->motion, now_ms);
    for (unsigned int i = 0; i < sizeof keys / sizeof *keys; ++i)
        if (keys[i] != state->motion.tracks[i].key) {
            Focal_work(state, FM_FOCAL_CHANGE_FRAME, layout_released);
            break;
        }
    layout_show(state);
    if (!moving && state->active) {
        state->active = 0;
        if (state->on_rest) state->on_rest(state->context);
    }
    return moving;
}

static int layout_place(void *context, uint16_t layer, double now_ms)
{
    struct fluid_layout *state = context;
    int changed = 0;
    (void)now_ms;
    for (unsigned int i = 0; i < state->count; ++i) {
        struct layout_item *item = &state->items[i];
        if (!item->body || Focal_Layer_index(item->body) == FOCAL_LAYER_NONE) continue;
        Clay_BoundingBox box;
        /* Measure in the item's unscaled space so a presence transition
         * cannot feed back into its own height. */
        const float height = Focal_Layer_boundsIn(item->body, item->frame, &box) ? box.height : 0;
        if (!item->measured || fluid_abs(height - item->height) > 0.125f) {
            item->height = height;
            item->measured = 1;
            changed = 1;
        }
    }
    layout_show(state);
    if (changed) {
        state->measured = 1;
        Focal_relayout(state);
    }
    if (state->motion.moving || state->active) Focal_startMotion(layer);
    return 0;
}

static void draw_item(const struct Focal_FluidLayoutProps *props, struct layout_item *item,
                      struct Focal_FluidLayoutTrack *track, int fit)
{
    const uint32_t key = track ? track->key : item->key;
    const int departing = track && !track->present;
    const float width = track ? fluid_max(1, track->motion.channels[LAYOUT_WIDTH].goal) : item->width;
    const float height = track ? fluid_max(1, track->motion.channels[LAYOUT_HEIGHT].goal) : item->height;
    FOCAL_KEYED(key) {
        const Clay_ElementId frame = FOCAL_ID("item");
        const Clay_ElementId body = FOCAL_ID("natural height");
        if (item && fit) {
            item->frame = frame.id;
            item->body = body.id;
        }
        Clay_FloatingElementConfig floating = {0};
        if (track) {
            floating = (Clay_FloatingElementConfig){
                .attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = track->present ? 1 : 0,
                .offset = {track->motion.channels[LAYOUT_X].goal, track->motion.channels[LAYOUT_Y].goal},
            };
        }
        FOCAL_LAYER(frame, .layout = {
            .sizing = {CLAY_SIZING_FIXED(width), fit && !track ? CLAY_SIZING_FIT(1) : CLAY_SIZING_FIXED(height)},
        }, .floating = floating, .clip = {.horizontal = fit && track != 0,
            .vertical = fit && track != 0}) {
            if (fit) {
                const float natural_width = item ? item->width : width;
                FOCAL_LAYER(body, .layout = {
                    .sizing = {CLAY_SIZING_FIXED(natural_width), CLAY_SIZING_FIT(0)},
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                }) {
                    props->draw(props->context, key, natural_width, 0, departing);
                }
            } else {
                props->draw(props->context, key, width, height, departing);
            }
        }
    }
}

void Focal_FluidLayout(struct Focal_FluidLayoutProps props)
{
    FOCAL_COMPONENT(FluidLayout) {
        struct fluid_layout *state = FOCAL_STATE(struct fluid_layout);
        const Clay_ElementId root = FOCAL_ID("layout");
        if (!state || !props.draw || !props.width) return;
        state->scope = Focal_scopeID();
        state->glass_group = Focal__FluidGlassGroup_here();
        Focal_FluidLayoutMotion_attach(&state->motion, root.id);
        const int uses_fit = layout_collect(state, &props);
        const int first_measure = uses_fit && !state->measured && !state->motion.initialized;
        state->on_start = props.on_start;
        state->on_rest = props.on_rest;
        state->context = props.context;
        if (!first_measure) {
            struct Focal_FluidLayoutTarget targets[FOCAL_FLUID_LAYOUT_ITEMS];
            layout_targets(state, targets, &props);
            const struct Focal_FluidLayoutMotionOptions options = {
                .spring = props.spring, .enter = props.enter, .exit = props.exit,
                .immediate = props.immediate || (Focal_accessibility() & FOCAL_REDUCED_MOTION),
                .instant_size = props.instant_size,
            };
            Focal_FluidLayoutMotion_set(&state->motion, targets, state->count, &options, Focal_nowMs());
        }
        /* The parent takes the layout's goal height at once. */
        const float height = fluid_max(0, state->motion.height.channels[0].goal);
        FOCAL_LAYER(root, .layout = {
            .sizing = {CLAY_SIZING_FIXED(props.width), first_measure ? CLAY_SIZING_FIT(0) : CLAY_SIZING_FIXED(height)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = props.gap,
        }) {
            if (first_measure) {
                /* Let Clay arrange the initial natural layout on the first
                 * frame. The placed boxes seed the springs without an entry animation. */
                const unsigned int row_count = props.horizontal ? state->count : state->columns;
                for (unsigned int i = 0; i < state->count; i += row_count) {
                    const unsigned int stop = i + row_count < state->count ? i + row_count : state->count;
                    CLAY(FOCAL_IDI("row", i), {.layout = {
                        .sizing = {CLAY_SIZING_FIXED(props.width), CLAY_SIZING_FIT(0)},
                        .childGap = props.horizontal ? props.gap : (unsigned short)state->gutter,
                    }}) {
                        for (unsigned int j = i; j < stop; ++j)
                            draw_item(&props, &state->items[j], 0, state->items[j].fit);
                    }
                }
            } else {
                for (unsigned int i = 0; i < sizeof state->motion.tracks / sizeof *state->motion.tracks; ++i) {
                    struct Focal_FluidLayoutTrack *track = &state->motion.tracks[i];
                    if (!track->key) continue;
                    struct layout_item *item = track->present ? layout_find(state->items, state->count, track->key) : 0;
                    if (item) state->fit_track[i] = item->fit;
                    draw_item(&props, item, track, state->fit_track[i]);
                }
            }
        }
        Focal_own(root.id, 0, layout_move, layout_place, state);
    }
}
