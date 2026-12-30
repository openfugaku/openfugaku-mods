#include "TextLayout.h"
#include "../core/TextMotion.h"
#include "../fluid_kit_internal.h"
#include "focal_components.h"
#include "fm_focal_host.h"
#include "focal_ui.h"

struct text_state {
    struct Focal_FluidTextMotion motion;
    uint32_t id;
    unsigned short size;
};

/* While a change rolls, each glyph is its own layer, laid out once; motion
 * only moves and fades them. */
static Clay_ElementId glyph_id(uint32_t label, unsigned int track)
{
    return Focal_idIndexed(label, CLAY_STRING("glyph"), track);
}

static void show_glyphs(const struct text_state *state)
{
    for (unsigned int i = 0; i < state->motion.count; ++i) {
        const uint32_t id = glyph_id(state->id, i).id;
        const uint16_t glyph = Focal_Layer_index(id);
        if (glyph == FOCAL_LAYER_NONE) continue;
        const struct Focal_FluidTextPose pose = Focal_FluidTextMotion_pose(&state->motion, i);
        /* The whole frame, not an offset from the declared one: Clay places
         * floating elements in zIndex order, so in a label that floats above
         * its own surroundings the glyphs were placed from the label's box in
         * the last pass. */
        Focal_setLayerFrame(glyph, pose.x, pose.y, Focal_Layer_width(id), state->size);
        Focal_setLayerOpacity(glyph, pose.alpha > 0.005f ? pose.alpha : 0);
    }
}

/* The roll ended: lay the label out once more as plain text. */
static int text_rested(void *context)
{
    Focal_relayout(context);
    return 0;
}

static int advance_text(void *context, uint16_t layer, double now_ms)
{
    struct text_state *state = context;
    (void)layer;
    const int moving = Focal_FluidTextMotion_follow(&state->motion, now_ms);
    if (moving) show_glyphs(state);
    else Focal_work(state, FM_FOCAL_CHANGE_FRAME, text_rested);
    return moving;
}

static int place_text(void *context, uint16_t layer, double now_ms)
{
    const struct text_state *state = context;
    (void)now_ms;
    if (state->motion.moving) {
        show_glyphs(state);
        Focal_startMotion(layer);
    }
    return 0;
}

static float advance_width(const char *bytes, int length, unsigned short size)
{
    const Clay_StringSlice text = {.chars = bytes, .baseChars = bytes, .length = length};
    Clay_TextElementConfig config = {.fontSize = size, .wrapMode = CLAY_TEXT_WRAP_NONE};
    return length > 0 ? Focal_measureText(text, &config).width : 0;
}

struct Focal_FluidTextLayout Focal_FluidText_prepare(Clay_ElementId id,
    struct Focal_FluidTextProps props)
{
    struct Focal_FluidTextLayout label = {
        .text = Focal_Fluid_text(props.text),
        .size = props.size ? props.size : 16,
    };
    struct Focal_FluidTextRun target;
    if (!Focal_FluidTextRun_read(&target, props.text, props.roll_digits)) {
        label.width = advance_width(label.text.chars, label.text.length, label.size);
        return label;
    }

    for (unsigned int i = 0; i < target.count; ++i) {
        struct Focal_FluidTextGlyph *glyph = &target.glyphs[i];
        glyph->x = target.width;
        target.width += advance_width(glyph->bytes, glyph->length, label.size);
    }
    label.width = target.width;
    FOCAL_COMPONENT(FluidText) FOCAL_KEYED(id.id) {
        struct text_state *state = FOCAL_STATE(struct text_state);
        if (state) {
            Focal_FluidTextMotion_attach(&state->motion, id.id);
            Focal_FluidTextMotion_set(&state->motion, &target, label.size,
                props.instant || state->size != label.size, Focal_nowMs());
            state->size = label.size;
            state->id = id.id;
            /* A rolling label takes its new width at once, as SwiftUI's
             * numeric text transition does: its parent is laid out once. */
            label.width = state->motion.width;
            label.motion = &state->motion;
            Focal_own(id.id, 0, advance_text, place_text, state);
        }
    }
    return label;
}

static void glyph_layers(uint32_t label, const struct Focal_FluidTextMotion *motion,
                         Clay_Color color, unsigned short size)
{
    const Clay_TextElementConfig config = {.fontSize = size, .textColor = color,
                                           .wrapMode = CLAY_TEXT_WRAP_NONE};
    for (unsigned int i = 0; i < motion->count; ++i) {
        const struct Focal_FluidTextGlyph *glyph = &motion->tracks[i].glyph;
        if (glyph->bytes[0] == ' ') continue;
        FOCAL_LAYER(glyph_id(label, i), .layout = {
            .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(size)},
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {
            CLAY_TEXT(Focal_text(glyph->bytes, glyph->length), CLAY_TEXT_CONFIG(config));
        }
    }
}

/* Floating glyphs must be ordered inside the label, including when the
 * label itself floats. Their layer properties still animate independently. */
struct glyph_paint {
    const struct Focal_FluidTextMotion *motion;
    Clay_Color color;
    uint32_t id;
    unsigned short size;
};

static void paint_glyphs(struct glyph_paint paint)
{
    glyph_layers(paint.id, paint.motion, paint.color, paint.size);
}
FOCAL_MEMOIZABLE(paint_glyphs, struct glyph_paint)

void Focal_FluidText_draw(Clay_ElementId id, const struct Focal_FluidTextLayout *label,
    Clay_Color color)
{
    const struct Focal_FluidTextMotion *motion = label->motion;
    const int moving = motion && motion->moving;
    FOCAL_LAYER(id, .layout = {
        .sizing = {CLAY_SIZING_FIXED(label->width > 0 ? label->width : 1),
                   CLAY_SIZING_FIXED(label->size)},
        .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .clip = {.vertical = moving}) {
        if (moving) {
            const struct glyph_paint paint = {motion, color, id.id, label->size};
            FOCAL_LAYER_MEMO_EVERY_PASS(Focal_id(id.id, CLAY_STRING("glyph paint")),
                paint_glyphs, &paint, 1,
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
        } else if (label->text.length) {
            CLAY_TEXT(label->text, CLAY_TEXT_CONFIG({.fontSize = label->size,
                .textColor = color, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

void Focal_FluidText(Clay_ElementId id, struct Focal_FluidTextProps props)
{
    const struct Focal_FluidTextLayout label = Focal_FluidText_prepare(id, props);
    Focal_FluidText_draw(id, &label, props.color.a ? props.color : Focal_theme()->text);
}
