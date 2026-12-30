#include "KeyActionRow.h"
#include "components_internal.h"
#include "key_cap.h"
#include "focal_gesture.h"

#include <stdint.h>
#include <string.h>

struct key_action_context {
    struct key_action_state *state;
    unsigned int index;
};

struct key_action_state {
    struct Focal_KeyActionRowDelegate delegate;
    void *context;
    struct key_action_context actions[FOCAL_HINTS];
};

struct action_hint {
    struct Focal_KeyCaption key;
    unsigned int index;
};

/* Reduce tracking for the whole row while keeping every caption and key size. */
static unsigned int fitting_tracking(const struct action_hint *hints,
                                     unsigned int count, float available,
                                     const struct Focal_Theme *theme)
{
    const struct Focal_KeyActionStyle *style = &theme->key_action;
    unsigned int tracking = style->caption_tracking;
    for (;;) {
        float width = count ? (count - 1u) * style->gap : 0.0f;
        Clay_TextElementConfig config = {.fontSize = (uint16_t)key_cap_scaled(theme, style->caption_size),
            .letterSpacing = tracking};
        for (unsigned int i = 0; i < count; ++i) {
            Clay_StringSlice text = {.chars = hints[i].key.caption,
                .baseChars = hints[i].key.caption,
                .length = (int32_t)strlen(hints[i].key.caption)};
            if (hints[i].key.vector || hints[i].key.label[0])
                width += key_cap_width(&hints[i].key, theme) + style->glyph_gap;
            width += Focal_measureText(text, &config).width;
        }
        if (width <= available || !tracking) return tracking;
        --tracking;
    }
}

static int action_tapped(void *context, const struct Focal_Gesture *gesture)
{
    const struct key_action_context *action = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    if (action->state->delegate.selected)
        action->state->delegate.selected(action->state->context, action->index);
    return 1;
}

/* The hints this body has words for; a page can pass hints it draws nothing for. */
static unsigned int drawn_hints(const struct Focal_FooterHint *hints, unsigned int count,
                                const struct Focal_Theme *theme,
                                struct action_hint actions[FOCAL_HINTS])
{
    unsigned int used = 0;
    for (unsigned int i = 0; i < count && i < FOCAL_HINTS; ++i) {
        if (!hints[i].text_resource && !hints[i].text) continue;
        char *caption = Focal_layoutText(FOCAL_TEXT_BYTES);
        if (!caption) continue;
        struct action_hint *action = &actions[used];
        if (Focal__keyCaption(theme, &hints[i], caption, FOCAL_TEXT_BYTES,
                              &action->key)) continue;
        if (action->key.caption[0]) {
            action->index = i;
            ++used;
        }
    }
    return used;
}

static void cells(const struct action_hint *actions, unsigned int used,
                  struct key_action_state *state, float available,
                  const struct Focal_Theme *theme, int has_context)
{
    const struct Focal_KeyActionStyle *style = &theme->key_action;
    const unsigned int tracking = fitting_tracking(actions, used, available, theme);
    for (unsigned int n = 0; n < used; ++n) {
        const unsigned int index = actions[n].index;
        const struct Focal_KeyCaption *key = &actions[n].key;
        FOCAL_KEYED(index) {
            const Clay_ElementId hint = FOCAL_ID("hint");
            state->actions[index].state = state;
            state->actions[index].index = index;
            if (has_context && state->delegate.selected)
                (void)Focal_Gesture_attach(hint.id, FOCAL_GESTURE_TAP, 0,
                                           action_tapped, &state->actions[index]);
            CLAY(FOCAL_ID("hint"), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0),
                                      CLAY_SIZING_FIXED(style->height)},
                           .layoutDirection = CLAY_LEFT_TO_RIGHT,
                           .childGap = style->glyph_gap,
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .interactive = true,
            }) {
                if (key->vector || key->label[0]) key_cap(FOCAL_ID("key"), key, theme);
                Clay_String caption = {.chars = key->caption,
                    .length = (int32_t)strlen(key->caption)};
                CLAY_TEXT(caption, CLAY_TEXT_CONFIG({
                    .fontSize = (uint16_t)key_cap_scaled(theme, style->caption_size), .letterSpacing = tracking,
                    .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
}

void Focal_KeyActionRow(struct Focal_KeyActionRowProps props)
{
    FOCAL_COMPONENT(KeyActionRow) {
        const struct Focal_Theme *theme = Focal_theme();
        struct key_action_state local = {0};
        const int has_context = Focal_hasContext();
        struct key_action_state *state = has_context ?
            FOCAL_STATE(struct key_action_state) : &local;
        if (!state || !theme || (!props.hints && props.count)) return;
        state->delegate = props.delegate ? *props.delegate :
            (struct Focal_KeyActionRowDelegate){0};
        state->context = props.context;
        const struct Focal_KeyActionStyle *style = &theme->key_action;
        const int footer = props.placement == FOCAL_KEY_ACTION_FOOTER;
        uint32_t anchor = props.anchor;
        if (footer) {
            CLAY(FOCAL_ID("footer"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                      CLAY_SIZING_FIXED(theme->guide_height)}},
                .backgroundColor = theme->background,
            }) {}
            anchor = FOCAL_ID("footer").id;
        }
        const float left = props.placement == FOCAL_KEY_ACTION_PICKER ?
            style->picker_left : style->left;
        float width = Clay_GetLayoutDimensions().width;
        if (has_context && anchor) {
            const float anchored_width = Focal_Layer_width(anchor);
            if (anchored_width > 0.0f) width = anchored_width;
        }
        const float available = width - left - style->left;
        struct action_hint actions[FOCAL_HINTS];
        const unsigned int used = drawn_hints(props.hints, props.count, theme, actions);
        /* Over the picture, one plate holds the row; a footer or a sheet is its own. */
        const int plate = used && (props.placement == FOCAL_KEY_ACTION_BAR ||
                                   props.placement == FOCAL_KEY_ACTION_PICKER);
        const Clay_ElementId row = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("row");
        FOCAL_LAYER(row,
            .layout = {.sizing = {CLAY_SIZING_FIT(0),
                                  CLAY_SIZING_FIXED(style->height)},
                       .padding = {style->padding_left, style->padding_right, 0, 0},
                       .layoutDirection = CLAY_LEFT_TO_RIGHT,
                       .childGap = style->gap},
            .backgroundColor = plate ? style->background : (Clay_Color){0},
            .floating = {.parentId = anchor,
                .offset = {.x = left - (float)style->padding_left, .y = -(float)style->bottom},
                .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_BOTTOM,
                                 .parent = CLAY_ATTACH_POINT_LEFT_BOTTOM},
                .zIndex = FOCAL_POPUP_OPTIONS_Z,
                .attachTo = anchor ? CLAY_ATTACH_TO_ELEMENT_WITH_ID : CLAY_ATTACH_TO_PARENT},
            .interactive = true) {
            cells(actions, used, state, available, theme, has_context);
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Settings actions",
              .description = "The footer places SET and CANCEL key captions below a settings card.", .height = 165) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 18, 18}, .childGap = 12) {
        static const struct Focal_FooterHint hints[] = {
            {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
            {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL"},
        };
        FOCAL_GROUP("settings") {
            FOCAL_GROUP_ROW("size", .label = "IMAGE SIZE", .value = "L 3:2");
        }
        FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 2, .placement = FOCAL_KEY_ACTION_FOOTER);
    }
}
#endif
