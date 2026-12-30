/* A modal alert whose message and result belong to its caller. */
#include "Confirmation.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_presentation.h"
#include "fm_focal_host_renderer.h"
#include "focal_ui.h"
#include "focal_scroll_view.h"
#include "x70_glyphs.h"

struct Focal_ConfirmationState {
    struct Focal_Confirmation dialog;
    struct Focal_ConfirmationDelegate delegate;
    void *context;
    struct Focal_FocusRequest focus;
    uint32_t anchor, underneath;
    unsigned char presented, single, accent, plain, no_wrap;
    Clay_Color alert_color, alert_ink;
    struct Focal_ConfirmationContent content;
    unsigned int screen_height;
    float message_max_height, message_overflow;
    uint32_t message_scroll;
};

static float confirmation_width(const struct Focal_Theme *theme, float screen_width, int wide)
{
    const float available = screen_width - 2.0f * theme->confirmation_margin_horizontal;
    if (available <= 0.0f) return 0.0f;
    return !wide && theme->confirmation_preferred_width < available ?
        theme->confirmation_preferred_width : available;
}

static float action_pitch(const struct Focal_Theme *theme, unsigned int screen_height)
{
    return Focal_Row_height(theme, screen_height) + (float)theme->dialog_button_spacing;
}

static void confirmation_header(const struct Focal_ConfirmationState *state)
{
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_Theme heading;
    if (state->alert_color.a || state->alert_ink.a) {
        heading = *theme;
        if (state->alert_color.a) heading.danger = state->alert_color;
        if (state->alert_ink.a) heading.text = state->alert_ink;
        theme = &heading;
    }
    FOCAL_THEME(theme) {
        FOCAL_WINDOW_TITLE_BAR(.title = &state->dialog.title,
                               .z_index = FOCAL_CONFIRMATION_Z + 3,
                               .appearance = FOCAL_TITLE_APPEARANCE_CONFIRMATION);
    }
}

static void message_lines(const struct Focal_ConfirmationState *state)
{
    const struct Focal_Confirmation *dialog = &state->dialog;
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_Color ink = state->content.text.a ? state->content.text :
                                                   (Clay_Color){20, 20, 20, 255};
    for (unsigned int i = 0; i < dialog->line_count; ++i) {
        Clay_String line = Focal_modelString(&dialog->lines[i]);
        unsigned int prefix = 0, glyph = 0;
        (void)Focal__leadingAsset(theme, line.chars, &prefix, &glyph);
        if (!glyph) {
            CLAY_TEXT(line, CLAY_TEXT_CONFIG({
                .fontSize = theme->text_size, .textColor = ink,
                .lineHeight = theme->confirmation_line_height,
                .wrapMode = CLAY_TEXT_WRAP_WORDS}));
            continue;
        }
        int left = 0;
        unsigned int width = theme->text_size;
        (void)FM_FocalRenderer_glyphBounds(glyph, theme->text_size, &left, &width);
        Clay_String icon = {.chars = line.chars, .length = (int32_t)prefix};
        line.chars += prefix;
        line.length -= prefix;
        while (line.length && line.chars[0] == ' ') { ++line.chars; --line.length; }
        Clay_ElementId icon_id = FOCAL_IDI("message-icon", i);
        CLAY(FOCAL_IDI("message-line", i), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .childGap = theme->confirmation_message_icon_gap,
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            CLAY(icon_id, {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width),
                                      CLAY_SIZING_FIXED(theme->text_size)}},
            }) {
                CLAY(FOCAL_IDI("message-glyph", i), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0),
                                          CLAY_SIZING_FIXED(theme->text_size)}},
                    .floating = {.parentId = icon_id.id,
                        .offset = {.x = -(float)left},
                        .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID,
                        .zIndex = FOCAL_CONFIRMATION_Z + 3},
                }) {
                    CLAY_TEXT(icon, CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                        .textColor = ink,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
            CLAY_TEXT(line, CLAY_TEXT_CONFIG({
                .fontSize = theme->text_size, .textColor = ink,
                .lineHeight = theme->confirmation_line_height,
                .wrapMode = CLAY_TEXT_WRAP_WORDS}));
        }
    }
    if (state->content.draw) state->content.draw(state->content.context);
}

static void confirmation_message(struct Focal_ConfirmationState *state)
{
    const struct Focal_Confirmation *dialog = &state->dialog;
    const struct Focal_Theme *theme = Focal_theme();
    /* A window with no message and no body draws no message area (no empty
     * bar); every X70 dialog names a message, so its look is unchanged. */
    if (!dialog->line_count && !state->content.draw) return;
    const Clay_Padding padding = {theme->confirmation_message_padding_x,
        theme->confirmation_message_padding_x, theme->confirmation_message_padding_top,
        theme->confirmation_message_padding_bottom};
    const float height = (float)(padding.top + padding.bottom) +
        (float)(dialog->line_count * theme->confirmation_line_height) + state->content.height;
    const int scrolls = state->message_max_height > 0.0f &&
        height > state->message_max_height;
    const Clay_ElementId scroll_id = FOCAL_ID("message-scroll");
    state->message_scroll = scrolls && state->content.draw ? scroll_id.id : 0;
    state->message_overflow = height - state->message_max_height;
    const struct Focal_ScrollViewStyle style = {
        .indicator_width = theme->scrollbar_width,
        .indicator_inset = theme->scrollbar_inset,
        .indicator_min_length = theme->scrollbar_min_length,
        .indicator_color = state->content.text.a ? state->content.text :
                                                   (Clay_Color){20, 20, 20, 160},
        .indicator_persistent = 1};
    const uint16_t border = state->plain ? 0u : theme->confirmation_border_width;
    CLAY(FOCAL_ID("message"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .padding = scrolls ? (Clay_Padding){0} : padding,
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = state->content.background.a ? state->content.background :
            state->plain ? (Clay_Color){0} : (Clay_Color){229, 229, 229, 255},
        .border = {.color = state->alert_color.a ? state->alert_color : theme->danger,
                   .width = {.left = border, .right = border, .bottom = border}},
    }) {
        if (!scrolls) {
            message_lines(state);
        } else {
            FOCAL_SCROLL_VIEW(scroll_id, &style,
                .sizing = {CLAY_SIZING_GROW(0),
                    CLAY_SIZING_FIXED(state->message_max_height)}) {
                CLAY(FOCAL_ID("message-lines"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                               .padding = padding,
                               .layoutDirection = CLAY_TOP_TO_BOTTOM},
                }) { message_lines(state); }
            }
        }
    }
}

static int has_alternate(const struct Focal_ConfirmationState *state)
{
    return !state->single && state->dialog.alternate.utf8[0] && state->delegate.alternate;
}

static const struct Focal_Text *action_label(const struct Focal_ConfirmationState *state,
                                             unsigned int index)
{
    if (!index) return &state->dialog.accept;
    if (index == 1 && has_alternate(state)) return &state->dialog.alternate;
    return &state->dialog.cancel;
}

/* A result can replace a question in the same presentation. Its first
 * row keeps the same size and index but carries a different action. */
static uint32_t action_key(const void *context, uint32_t index)
{
    const struct Focal_Text *label = action_label(context, index);
    return Focal_LayerLayout_propsHash(label, sizeof *label);
}

static void confirmation_action(const void *component_props)
{
    const struct Focal_LazyRow *cell = component_props;
    const struct Focal_ConfirmationState *state = cell->context;
    const struct Focal_Theme *theme = Focal_theme();
    const unsigned short spacing = theme->dialog_button_spacing;
    FOCAL_COMPONENT(ConfirmationAction) {
        FOCAL_KEYED(cell->index) {
            CLAY(FOCAL_ID("row"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .padding = {spacing, spacing, spacing, 0}},
                .border = {.color = theme->dialog_actions,
                           .width = {.left = spacing, .right = spacing, .top = spacing}},
                /* Without it a tap on a button reaches the panel, which dismisses. */
                .interactive = true,
            }) {
                CLAY(FOCAL_ID("button"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                  .y = CLAY_ALIGN_Y_CENTER}},
                }) {
                    CLAY_TEXT(Focal_modelString(action_label(state, cell->index)),
                        CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                            .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
    }
}

static void answered(struct Focal_ConfirmationState *state, int accepted, int dismissed)
{
    if (state->delegate.answered)
        state->delegate.answered(state->context, accepted, dismissed);
}

static void selected(void *context, uint32_t index)
{
    struct Focal_ConfirmationState *state = context;
    if (index == 1 && has_alternate(state)) state->delegate.alternate(state->context);
    else answered(state, index == 0u, 0);
}

static void focused(void *context, uint32_t index)
{
    struct Focal_ConfirmationState *state = context;
    if (state->delegate.focused)
        state->delegate.focused(state->context, index);
}

static void rows_changed(void *context, const struct Focal_LazyRows *rows)
{
    struct Focal_ConfirmationState *state = context;
    if (state->delegate.rows) state->delegate.rows(state->context, rows);
}

static void dismissed(void *context)
{
    answered(context, 0, 1);
}

static void moved_out(void *context)
{
    struct Focal_ConfirmationState *state = context;
    if (state->delegate.moved_out) state->delegate.moved_out(state->context);
}

static float action_row_length(const void *context, uint32_t index)
{
    const struct Focal_ConfirmationState *state = context;
    (void)index;
    return action_pitch(Focal_theme(), state->screen_height);
}

static void action_focus(const void *props)
{
    const struct Focal_LazyDecoration *decoration = props;
    const struct Focal_ConfirmationState *state = decoration->list->context;
    const unsigned short spacing = Focal_theme()->dialog_button_spacing;
    CLAY(FOCAL_ID("action-inset"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {spacing, spacing, spacing, 0}},
    }) {
        FOCAL_FOCUS_BAR(.focused = 1, .stripe = 1, .accent = state->accent);
    }
}

static void confirmation_pointer(const void *context)
{
    (void)context;
    FOCAL_POINTER(.z_index = FOCAL_CONFIRMATION_Z + 3);
}

static int page_message(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct Focal_ConfirmationState *state = context;
    struct Focal_ScrollMetrics metrics;
    (void)layer;
    if (!state->message_scroll || event->kind != FOCAL_MOVE ||
        (event->direction != FOCAL_LEFT && event->direction != FOCAL_RIGHT) ||
        !Focal_ScrollView_metrics(state->message_scroll, &metrics))
        return 0;
    const float page = metrics.viewport.height * 0.75f;
    float end = metrics.rest_offset + (event->direction == FOCAL_RIGHT ? page : -page);
    if (end < 0) end = 0;
    if (end > state->message_overflow) end = state->message_overflow;
    if (end == metrics.rest_offset) return 0;
    return Focal_ScrollView_scrollToID(state->message_scroll, end, 0, (uint32_t)event->time_ms);
}

static void confirmation_content(struct Focal_ConfirmationState *state)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_Dimensions screen = Focal_screenSize();
    const unsigned int screen_height = (unsigned int)screen.height;
    const float pitch = action_pitch(theme, screen_height);
    const unsigned int actions = state->single ? 1u : 2u + has_alternate(state);
    state->screen_height = screen_height;
    state->message_max_height = (float)screen_height -
        (state->plain ? 0.0f : (float)theme->confirmation_title_height) -
        ((float)actions * pitch + (float)theme->dialog_button_spacing);

    if (!state->plain) CLAY(FOCAL_ID("header"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0),
            CLAY_SIZING_FIXED(theme->confirmation_title_height)}}}) {
        confirmation_header(state);
    }
    CLAY(FOCAL_ID("message-area"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {
        confirmation_message(state);
    }
    const struct Focal_ScrollViewStyle scroll_style = {
        .indicator_width = theme->scrollbar_width,
        .indicator_inset = theme->scrollbar_inset,
        .indicator_min_length = theme->scrollbar_min_length,
        .indicator_color = theme->scrollbar_color};
    CLAY(FOCAL_ID("action-background"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = theme->background,
    }) {
        FOCAL_SCROLL_VIEW(FOCAL_ID("actions-scroll"), &scroll_style,
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED((float)actions * pitch)}) {
            const struct Focal_LazyListProps list = {
                .count = actions, .row_length = action_row_length,
                .row = confirmation_action, .row_key = action_key,
                .focus_decoration = action_focus,
                .focus_decoration_revision = state->accent,
                .on_select = selected, .on_focus = focused, .on_rows = rows_changed,
                .context = state, .wraps = state->no_wrap ? 0 : 1, .focus = state->focus,
                .event_first = page_message,
            };
            (void)Focal_LazyList(FOCAL_ID("actions"), &list);
        }
        /* The frame closes below the last button as it does between them. */
        CLAY(FOCAL_ID("actions-inset"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                CLAY_SIZING_FIXED(theme->dialog_button_spacing)}},
            .backgroundColor = theme->dialog_actions,
        }) {}
    }
}

void Focal_Confirmation(struct Focal_ConfirmationProps props)
{
    FOCAL_COMPONENT(Confirmation) {
        struct Focal_ConfirmationState *state = FOCAL_STATE(struct Focal_ConfirmationState);
        const struct Focal_Theme *theme = Focal_theme();
        if (!state || !props.dialog || !theme) return;
        state->dialog = *props.dialog;
        state->delegate = props.delegate ? *props.delegate :
            (struct Focal_ConfirmationDelegate){0};
        state->context = props.context;
        state->focus = props.focus;
        state->anchor = state->dialog.body ? 0 : props.anchor;
        state->underneath = props.underneath;
        state->presented = props.presented;
        state->single = props.single;
        state->accent = props.accent;
        state->plain = props.plain;
        state->no_wrap = props.no_wrap;
        state->alert_color = props.alert_color;
        state->alert_ink = props.alert_ink;
        const Clay_Dimensions screen = Focal_screenSize();
        const float width = confirmation_width(theme, screen.width, props.wide || state->dialog.body);
        state->content = state->dialog.body ?
            state->dialog.body(&state->dialog, width - 2.0f * theme->confirmation_message_padding_x) :
            props.content;
        const float pointer = (float)theme->popup_pointer_size;
        const Clay_FloatingAttachPoints centered = {
            .element = CLAY_ATTACH_POINT_CENTER_CENTER,
            .parent = CLAY_ATTACH_POINT_CENTER_CENTER};
        const Clay_FloatingAttachPoints anchored = {
            .element = CLAY_ATTACH_POINT_LEFT_CENTER,
            .parent = CLAY_ATTACH_POINT_RIGHT_CENTER};
        const struct Focal_PresentationStyle style = {
            .push = {theme->push_sheet_scrim.a / 255.0f, 1.0f, 0.0f},
            .scrim_color = {theme->push_sheet_scrim.r,
                            theme->push_sheet_scrim.g,
                            theme->push_sheet_scrim.b, 255},
            .shadow = &theme->dialog_shadow,
            .z = FOCAL_CONFIRMATION_Z,
        };
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} :
            FOCAL_ID("presentation");
        const struct Focal_PresentationProps presentation = {
            .presented = state->presented,
            .attach_to = state->anchor,
            .attach_to_root = props.attach_to_root,
            .attach = state->anchor ? anchored : centered,
            .panel_size = {width, 0.0f},
            .panel_background = theme->dialog_actions,
            .anchor = confirmation_pointer,
            .anchor_offset = {-(width + pointer) / 2.0f, 0.0f},
            .anchor_size = state->anchor ? (Clay_Dimensions){pointer, pointer} : (Clay_Dimensions){0},
            .underneath_id = state->underneath,
            .focus_id = FOCAL_ID("actions").id,
            .dismiss_direction = FOCAL_LEFT,
            .on_dismiss = dismissed,
            .on_dismissed = moved_out,
            .context = state,
        };
        if (Focal_Presentation_open(id, &style, &presentation)) {
            confirmation_content(state);
            Focal_Presentation_close();
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Format an SD card",
              .description = "A red title and explicit OK and CANCEL choices distinguish a destructive format confirmation.", .height = 480) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_Confirmation dialog = {
            .title = {.label = {.utf8 = "FORMAT"}},
            .lines = {{.utf8 = "FORMAT THE SD CARD?"}, {.utf8 = "ALL DATA WILL BE ERASED."}},
            .line_count = 2,
            .accept = {.utf8 = "OK"}, .cancel = {.utf8 = "CANCEL"},
        };
        FOCAL_CONFIRMATION(.dialog = &dialog, .presented = 1, .accent = FOCAL_ACCENT_RED,
                           .focus = {.index = 1, .serial = 1});
    }
}

FOCAL_PREVIEW("Storage notice",
              .description = "A plain one-button alert explains why a photo cannot be saved.", .height = 320) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_Confirmation dialog = {
            .lines = {{.utf8 = "THE SD CARD IS FULL."}}, .line_count = 1, .accept = {.utf8 = "OK"},
        };
        FOCAL_CONFIRMATION(.dialog = &dialog, .presented = 1, .plain = 1, .single = 1);
    }
}
#endif
