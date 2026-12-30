#include "OptionList.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_presentation.h"
#include "focal_ui.h"
#include "focal_scroll_view.h"
#include "x70_glyphs.h"
#include "x70_icons.h"
#include "x70_vectors.h"

#include <stdint.h>
#include <string.h>

enum {
    OPTION_LIST_KNOWN_ROWS = 256,
    /* A sheet asks for the glyphs of the options this near the one it opens on. */
    OPTION_LIST_SHEET_AHEAD = 8,
};

struct Focal_OptionListState {
    struct Focal_OptionListSource source;
    struct Focal_OptionListDelegate delegate;
    void *context;
    struct Focal_Row scratch, title;
    struct Focal_FooterHint hints[FOCAL_HINTS];
    char description[FOCAL_TEXT_BYTES];
    unsigned int hint_count, count, icon_column, icon_limit;
    void (*band)(void *context);
    float band_height;
    unsigned short page;
    int current;
    struct Focal_FocusRequest focus;
    uint32_t id, scroll_id, list_id, hint_id;
    uint32_t anchor, underneath, scope;
    float row_height, panel_height;
    float measured_width, measured_screen_width;
    const struct Focal_Theme *measured_theme;
    const void *measured_context;
    int (*measured_row)(const void *, unsigned int, struct Focal_Row *);
    uint32_t (*measured_source_revision)(const void *);
    uint32_t measured_revision;
    unsigned int measured_count, measured_column;
    unsigned char measured_sheet, measured_valid;
    /* The rows measured with their own glyphs' metrics (a bit each), and the
     * widest of them: they aren't asked again while others are to come. */
    uint32_t measured_known[OPTION_LIST_KNOWN_ROWS / 32u];
    float known_width;
    unsigned int known_column;
    unsigned char known_tagged;
    unsigned char presented, sheet, has_title, accent;
};

enum {
    OPTION_LIST_SCROLL_PART = 4,
    OPTION_LIST_ROWS_PART = 5,
    OPTION_LIST_HINT_PART = 6,
};

uint32_t Focal_OptionList_panelID(uint32_t list)
{
    return list ? Focal_Presentation_panelID(list) : 0;
}

unsigned int Focal_OptionList_focused(uint32_t list)
{
    return Focal__lazyFocused(list, OPTION_LIST_ROWS_PART);
}

int Focal_OptionList_rows(uint32_t list, struct Focal_LazyRows *out)
{
    return Focal__lazyRows(list, OPTION_LIST_ROWS_PART, out);
}

void Focal_OptionList_scrollMetrics(uint32_t list,
                                     struct Focal_ScrollMetrics *out)
{
    Focal__lazyScrollMetrics(list, OPTION_LIST_SCROLL_PART, out);
}

int Focal_OptionList_scrollTo(uint32_t list, float offset, int immediate,
                               uint32_t now_ms)
{
    return Focal__lazyScrollTo(list, OPTION_LIST_SCROLL_PART, offset,
                              immediate, now_ms);
}

static float popup_measure(struct Focal_OptionListState *state)
{
    const struct Focal_OptionListSource *source = &state->source;
    void *context = state->context;
    const unsigned int count = state->count;
    const int sheet = state->sheet;
    /* The row the list opens on. */
    const unsigned int near = state->focus.serial ? state->focus.index :
        state->current > 0 ? (unsigned int)state->current : 0u;
    const struct Focal_Theme *theme = Focal_theme();
    Clay_TextElementConfig config = {.wrapMode = CLAY_TEXT_WRAP_NONE};
    int tagged = state->known_tagged;
#ifdef XP4_TARGET
    /* The panel's borders lie inside its width, one of them past the screen's edge; without them the widest option
     * condensed by a pixel's worth, and stood narrower than the others. */
    const float borders = (float)theme->popup_border_width + 1.0f;
#else
    const float borders = 0.0f;
#endif
    float label_width = state->known_width;
    unsigned int column = state->known_column;
    struct Focal_Row row;
    for (unsigned int i = 0; i < count; ++i) {
        Clay_StringSlice text;
        uint32_t *known = i < OPTION_LIST_KNOWN_ROWS ? &state->measured_known[i / 32u] : 0;
        const uint32_t bit = 1u << (i % 32u);
        /* The glyphs of a long list don't fit the atlas at once: a row whose
         * glyphs went for another's must not ask for them again. */
        if (known && (*known & bit)) continue;
        const int estimates = Focal_measureEstimated();
        int row_tagged = 0;
        unsigned int row_column = 0;
        if (!source->row || !source->row(context, i, &row)) continue;
        text.chars = row.label.utf8;
        text.length = (int32_t)strlen(row.label.utf8);
        text.baseChars = text.chars;
        config.fontSize = row.label_secondary ? theme->group.detail_size : theme->text_size;
#ifndef XP4_TARGET
        config.letterSpacing = (uint16_t)(!row.label_width && Focal__trackable(text.chars, text.length) ?
                                          theme->row_letter_spacing : 0);
#endif
        struct Focal_ResolvedAsset asset = {0};
        unsigned int role = row.icon_role ? row.icon_role :
            row.value_vector_role ? row.value_vector_role : row.value_icon_role;
        (void)Focal__resolveAsset(theme, role, &asset);
        unsigned int glyph = asset.kind == FOCAL_ASSET_KIND_GLYPH ? asset.id : row.icon_glyph;
        unsigned int icon_width = theme->icon_column_width;
        if (glyph) {
            char icon[5];
            Clay_StringSlice icon_text = {.chars = icon, .baseChars = icon,
                .length = (int32_t)x70_utf8_encode(icon, glyph)};
            Clay_TextElementConfig icon_config = {.fontSize = theme->icon_size};
            float measured = Focal_measureText(icon_text, &icon_config).width;
            if (measured > icon_width) icon_width = (unsigned int)(measured + 0.999f);
        } else if (theme->icon_size > icon_width) icon_width = theme->icon_size;
        /* A row with stock artwork instead of a role draws it in a cell sized
         * by the vector itself (Focal__listIcon's leading cell). */
        if (row.icon_vector) {
            unsigned int width = 0;
            icon_width = theme->icon_vector_left + theme->icon_vector_height;
            if (!x70_vectors_measure(row.icon_vector, theme->icon_vector_height, &width) && width)
                icon_width = theme->icon_vector_left + width;
        }
        if ((role || glyph || row.icon_vector) && icon_width > row_column)
            row_column = icon_width;
        if (row_column > column) column = row_column;
        /* A sheet's width is the screen's; the labels near the row it opens on are
         * measured all the same, so that their glyphs are wanted when the list
         * opens and none is first met as a row scrolls into view. Not all of a
         * long list's: they push the shown rows' glyphs out of the atlas. */
        if (sheet && (i + OPTION_LIST_SHEET_AHEAD < near || i > near + OPTION_LIST_SHEET_AHEAD)) {
            if (known && Focal_measureEstimated() == estimates) {
                *known |= bit;
                if (row_column > state->known_column) state->known_column = row_column;
            }
            continue;
        }
        const float trailing = row.opens ?
            (float)(theme->value_gap + theme->chevron_width + theme->scrollbar_inset +
                    theme->scrollbar_picked_width) : (float)theme->popup_label_right;
        float option = (float)theme->popup_label_left + trailing + borders +
            Focal_measureText(text, &config).width;
        if (row.value.utf8[0]) {
            Clay_StringSlice tag = {.chars = row.value.utf8, .baseChars = row.value.utf8,
                                    .length = (int32_t)strlen(row.value.utf8)};
            config.fontSize = theme->popup_tag_size;
            config.letterSpacing = 0;
#ifdef XP4_TARGET
            /* A mark alone, one pictogram, is no readout: it stands at the row's end and never changes. */
            const float mark = Focal_measureText(tag, &config).width;
            if ((unsigned char)tag.chars[0] >= 0xf0u && tag.length == 4)
                option += mark + (float)theme->value_gap + (float)theme->popup_tag_right -
                    (float)theme->popup_label_right;
            else row_tagged = 1;
#else
            (void)Focal_measureText(tag, &config);
            row_tagged = 1;
#endif
        }
        if (sheet) option = 0.0f;
        if (option > label_width) label_width = option;
        tagged |= row_tagged;
        if (known && Focal_measureEstimated() == estimates) {
            *known |= bit;
            if (option > state->known_width) state->known_width = option;
            if (row_column > state->known_column) state->known_column = row_column;
            state->known_tagged |= (unsigned char)row_tagged;
        }
    }
    state->icon_column = column;
    if (sheet) return Focal_screenSize().width - (float)theme->popup_window_left;
    /* A tagged popup and its pointer share the right half. Fit the tag
     * inside its row so changing the readout never moves the anchor. */
    if (tagged) return Focal_screenSize().width / 2 - theme->popup_pointer_size -
        theme->popup_pointer_gap;
    if (column) label_width += column + theme->popup_icon_gap;
    return label_width > theme->popup_min_width ? label_width : theme->popup_min_width;
}

static float popup_width(struct Focal_OptionListState *state,
                         const struct Focal_Theme *theme, float screen_width)
{
    uint32_t revision = state->source.revision ? state->source.revision(state->context) : 0;
    const int same = state->source.revision &&
        state->measured_revision == revision && state->measured_count == state->count &&
        state->measured_sheet == state->sheet && state->measured_theme == theme &&
        state->measured_screen_width == screen_width && state->measured_context == state->context &&
        state->measured_row == state->source.row &&
        state->measured_source_revision == state->source.revision;
    if (same && state->measured_valid) {
        state->icon_column = state->measured_column;
        return state->measured_width;
    }
    if (!same) {
        memset(state->measured_known, 0, sizeof state->measured_known);
        state->known_width = 0.0f;
        state->known_column = 0;
        state->known_tagged = 0;
    }
    const float width = popup_measure(state);
    /* A width measured while a glyph's metrics had not arrived is an
     * estimate: it is measured again when the frame is laid out again. */
    state->measured_valid = state->source.revision &&
        state->source.revision(state->context) == revision && !Focal_measureEstimated();
    if (!state->sheet && Focal_measureEstimated()) Focal_remeasureOnArrival();
    state->measured_revision = revision;
    state->measured_count = state->count;
    state->measured_sheet = state->sheet;
    state->measured_theme = theme;
    state->measured_screen_width = screen_width;
    state->measured_context = state->context;
    state->measured_row = state->source.row;
    state->measured_source_revision = state->source.revision;
    state->measured_column = state->icon_column;
    state->measured_width = width;
    return width;
}

static uint32_t row_key(const void *context, uint32_t index)
{
    const struct Focal_OptionListState *state = context;
    struct Focal_Row row = {0};
    if (!state->source.row || !state->source.row(state->context, index, &row))
        memset(&row, 0, sizeof row);
    uint32_t content = Focal_LayerLayout_propsHash(&row, sizeof row);
    int current = state->source.current ?
        state->source.current(state->context) : state->current;
    return Focal_childID(Focal_childID(state->scope, index),
                         Focal_childID(content, current == (int)index));
}

static int can_focus(const void *context, uint32_t index)
{
    const struct Focal_OptionListState *state = context;
    return !state->source.allowed || state->source.allowed(state->context, index);
}

static void selected(void *context, uint32_t index)
{
    struct Focal_OptionListState *state = context;
    if (state->delegate.chosen) state->delegate.chosen(state->context, index);
}

static int input(void *context, uint16_t layer, const struct Focal_Event *event)
{
    struct Focal_OptionListState *state = context;
    unsigned int index = Focal_LazyList_focused(state->list_id, FOCAL_LAZY_NO_FOCUS);
    (void)layer;
    return state->delegate.input && index < state->count &&
        state->delegate.input(state->context, index, event);
}

static void focused(void *context, uint32_t index)
{
    struct Focal_OptionListState *state = context;
    if (state->delegate.focused) state->delegate.focused(state->context, index);
}

static void rows_changed(void *context, const struct Focal_LazyRows *rows)
{
    struct Focal_OptionListState *state = context;
    if (state->delegate.rows) state->delegate.rows(state->context, rows);
}

static void dismissed(void *context)
{
    struct Focal_OptionListState *state = context;
    if (state->delegate.dismissed) state->delegate.dismissed(state->context);
}

static void moved_out(void *context)
{
    struct Focal_OptionListState *state = context;
    if (state->delegate.moved_out) state->delegate.moved_out(state->context);
}

static void option_cell(const void *data)
{
    const struct Focal_LazyRow *cell = data;
    const struct Focal_OptionListState *state = cell->context;
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_Row *row = (struct Focal_Row *)&state->scratch;
    int checkbox, current;
    const int limited = state->icon_limit && state->icon_column > state->icon_limit;
    const unsigned int column = limited ? state->icon_limit : state->icon_column;
    float checkbox_left = theme->popup_label_left;
    float label_left = checkbox_left + theme->popup_checkbox_size + theme->popup_icon_gap;
    unsigned int role;
    if (!state->source.row || !state->source.row(state->context, cell->index, row))
        memset(row, 0, sizeof *row);
    checkbox = row->kind == FOCAL_ROW_KIND_CHECKBOX_ON ||
        row->kind == FOCAL_ROW_KIND_CHECKBOX_OFF;
    current = state->source.current ?
        state->source.current(state->context) == (int)cell->index :
        state->current == (int)cell->index;
    if (state->sheet && state->has_title) {
        unsigned int width = Focal__titleIconWidth(&state->title, theme);
        checkbox_left = theme->popup_title_left +
            (width ? ((float)width - theme->popup_checkbox_size) / 2.0f : 0.0f);
        label_left = theme->popup_title_left +
            (width ? width : theme->popup_checkbox_size) + theme->popup_title_icon_gap;
    }
    role = row->icon_role ? row->icon_role :
        row->value_vector_role ? row->value_vector_role : row->value_icon_role;
    FOCAL_COMPONENT(OptionListRow) {
        FOCAL_KEYED(cell->index) {
            CLAY(FOCAL_ID("cell"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .border = {.color = state->sheet ? theme->separator : theme->popup_separator,
                           .width = {.top = state->sheet ? theme->row_gap :
                               cell->index ? theme->popup_border_width : 0}},
                .interactive = true,
            }) {
                CLAY(FOCAL_ID("check-column"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(checkbox ? label_left :
                                                               theme->popup_label_left),
                                          CLAY_SIZING_GROW(0)},
                               .padding = {.left = checkbox ? (unsigned short)checkbox_left :
                                               theme->popup_check_left},
                               .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                }) {
                    if (checkbox) {
                        FOCAL_CHECKBOX(.checked = row->kind == FOCAL_ROW_KIND_CHECKBOX_ON,
                                       .accent = state->accent);
                    } else if (current) {
                        FOCAL_CHECKMARK(.text_size = theme->text_size,
                                        .accent = state->accent,
                                        .tone = FOCAL_CHECKMARK_ACCENT);
                    }
                }
                if (column) {
                    CLAY(FOCAL_ID("option-icon"), {
                        .layout = {
                            .sizing = {limited ? CLAY_SIZING_FIXED(column + theme->popup_icon_gap) :
                                                 CLAY_SIZING_FIT(column + theme->popup_icon_gap),
                                       CLAY_SIZING_GROW(0)},
                            .padding = {.right = theme->popup_icon_gap},
                            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                        },
                    }) {
                        if (!checkbox) Focal__listIcon(row, role, state->accent);
                    }
                }
                FOCAL_LIST_ITEM(
                    .row = row, .appearance = FOCAL_LIST_ITEM_OPTION,
                    .clip_label = state->band_height > 0.0f,
                );
            }
        }
    }
}

static void focus_bar(const void *data)
{
    const struct Focal_LazyDecoration *decoration = data;
    const struct Focal_OptionListState *state = decoration->list->context;
    FOCAL_FOCUS_BAR(
        .focused = 1, .accent = state->accent,
    );
}

static float row_pitch(const void *context, uint32_t index)
{
    (void)index;
    return ((const struct Focal_OptionListState *)context)->row_height;
}

static void popup_pointer(const void *props)
{
    (void)props;
    FOCAL_POINTER(.z_index = FOCAL_ICON_SHADOW_Z);
}

static void popup_description(const char *text, const struct Focal_Theme *theme, int multiline)
{
    FOCAL_LAYER(FOCAL_ID("description"),
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {theme->popup_title_left, theme->popup_label_right, 0, 0},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->background,
        .border = {.color = theme->separator, .width = {.top = theme->row_gap}}) {
        Clay_String words = {.chars = text, .length = (int32_t)strlen(text)};
        CLAY_TEXT(words, CLAY_TEXT_CONFIG({.fontSize = multiline && theme->group.detail_size ?
            theme->group.detail_size : theme->text_size,
            .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_WORDS}));
    }
}

static void option_list_body(struct Focal_OptionListState *state)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ScrollViewStyle scroll_style = {
        .indicator_width = theme->scrollbar_width,
        .indicator_inset = theme->scrollbar_inset,
        .indicator_min_length = theme->scrollbar_min_length,
        .indicator_color = theme->scrollbar_color,
        .indicator_persistent = 1};
    const float row_height = state->row_height;
    const unsigned short border = state->sheet ? 0 : theme->popup_border_width;
    float body_height = state->panel_height - (state->sheet ? theme->title_height : 0) - 2.0f * border;
    int guide = state->sheet && state->hint_count;
    int described = state->sheet && state->description[0];
    int multiline = described && strchr(state->description, '\n');
    float rows_height = (float)state->count * row_height;
    if (guide) body_height -= theme->guide_height + theme->popup_guide_bottom;
    body_height -= state->band_height;
    if (described) {
        /* The theme's rows (two-line help on X-Processor 5) or two for a text that breaks its line. */
        unsigned int rows = theme->option_description_rows > 1u ? theme->option_description_rows : 1u;
        if (multiline && rows < 2u) rows = 2u;
#ifdef XP4_TARGET
        /* A text wider than the sheet wraps to a second line. */
        if (rows < 2u) {
            Clay_TextElementConfig font = {.fontSize = theme->text_size, .wrapMode = CLAY_TEXT_WRAP_NONE};
            const Clay_StringSlice words = {.chars = state->description, .baseChars = state->description,
                                            .length = (int32_t)strlen(state->description)};
            if (Focal_measureText(words, &font).width > Focal_screenSize().width -
                (float)(theme->popup_window_left + theme->popup_title_left + theme->popup_label_right)) rows = 2u;
        }
#endif
        const float kept = (float)rows * row_height;
        if (rows_height > body_height - kept) rows_height = body_height - kept;
    }
    if (state->sheet && state->has_title)
        FOCAL_POPUP_TITLE_BAR(.title = &state->title);
    if (state->band_height > 0.0f)
        CLAY(FOCAL_ID("band"), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                                      CLAY_SIZING_FIXED(state->band_height)}}}) {
            state->band(state->context);
        }
    FOCAL_SCROLL_VIEW(((Clay_ElementId){.id = state->scroll_id}), &scroll_style,
        .sizing = {CLAY_SIZING_GROW(0), described ?
            CLAY_SIZING_FIXED(rows_height) : state->sheet ?
            CLAY_SIZING_FIXED(body_height) : CLAY_SIZING_GROW(0)}) {
        struct Focal_LazyListProps list_props = {
            .count = state->count,
            /* Rows read at an unchanged revision keep their cells. */
            .revision = state->source.revision ? state->source.revision(state->context) : 0,
            .row_length = row_pitch,
            .row = option_cell,
            .row_key = row_key,
            .focus_decoration = focus_bar,
            .can_focus = can_focus,
            .on_select = selected,
            .event_first = input,
            .on_focus = focused,
            .on_rows = rows_changed,
            .context = state,
            .focus_margin = 0.0f,
            /* A sheet's rows start under its title band: reveal them in whole
             * rows so no row is left cut by the band's edge. */
            .row_reveal = (uint8_t)state->sheet,
            .wraps = 1,
            .focus = state->focus,
        };
        (void)Focal_LazyList(((Clay_ElementId){.id = state->list_id}), &list_props);
    }
    if (described) popup_description(state->description, theme, multiline);
    if (guide) {
        FOCAL_KEY_ACTION_ROW(
            .id = state->hint_id,
            .hints = state->hints,
            .count = state->hint_count,
            .placement = FOCAL_KEY_ACTION_PANEL,
        );
    }
}

void Focal_OptionList(struct Focal_OptionListProps props)
{
    FOCAL_COMPONENT(OptionList) {
        struct Focal_OptionListState *state = FOCAL_STATE(struct Focal_OptionListState);
        if (!state || !props.source || !props.source->row) return;
        const Clay_ElementId list_id = props.id ?
            (Clay_ElementId){.id = props.id} : FOCAL_ID("panel");
        state->id = list_id.id;
        const uint32_t page_id = props.page ? Focal_childID(state->id, 0x100u + props.page) : state->id;
        const int turned = state->list_id && state->page != props.page;
        state->page = props.page;
        state->scroll_id = Focal_childID(page_id, OPTION_LIST_SCROLL_PART);
        state->list_id = Focal_childID(page_id, OPTION_LIST_ROWS_PART);
        state->hint_id = Focal_childID(state->id, OPTION_LIST_HINT_PART);
        state->source = *props.source;
        state->delegate = props.delegate ? *props.delegate :
            (struct Focal_OptionListDelegate){0};
        state->context = props.context;
        state->scope = Focal_scopeID();
        if (props.title) state->title = *props.title;
        state->has_title = props.title != 0;
        const size_t description_length = props.description ? strlen(props.description) : 0;
        const size_t description_copy = description_length < sizeof state->description - 1u ?
            description_length : sizeof state->description - 1u;
        if (description_copy) memcpy(state->description, props.description, description_copy);
        state->description[description_copy] = '\0';
        state->hint_count = props.hint_count < FOCAL_HINTS ? props.hint_count : FOCAL_HINTS;
        if (props.hints && state->hint_count)
            memcpy(state->hints, props.hints, state->hint_count * sizeof state->hints[0]);
        state->count = props.count;
        state->current = props.current;
        state->focus = props.focus;
        state->anchor = props.anchor;
        state->underneath = props.underneath;
        state->presented = props.presented;
        state->sheet = !props.anchor;
        state->icon_limit = props.icon_column;
        state->band = props.band;
        state->band_height = state->sheet && props.band ? props.band_height : 0.0f;
        state->accent = props.accent;
        const struct Focal_Theme *theme = Focal_theme();
        const Clay_Dimensions screen = Focal_screenSize();
        state->row_height = Focal_Row_height(theme, screen.height);
        if (state->band_height > 0.0f && state->row_height > 0.0f) {
            /* The band takes part of a row: fit whole rows into what is left. */
            const float left = screen.height - theme->title_height - state->band_height -
                (state->hint_count ? theme->guide_height + theme->popup_guide_bottom : 0);
            const unsigned int rows = (unsigned int)(left / state->row_height + 0.6f);
            if (rows) state->row_height = left / (float)rows;
        }
        const float width = popup_width(state, theme, screen.width);
        const struct Focal_PresentationStyle style = {
            .push = state->sheet ?
                (struct Focal_PushStyle){theme->push_sheet_scrim.a / 255.0f,
                    theme->push_sheet_scale, theme->push_sheet_drop} :
                (struct Focal_PushStyle){theme->popup_scrim.a / 255.0f, 1.0f, 0.0f},
            .scrim_color = {0, 0, 0, 255},
            .shadow = &theme->window_shadow,
            .duration_ms = state->sheet ? 0 : theme->popup_motion_duration_ms,
            .z = FOCAL_POPUP_OUTSIDE_Z,
        };
        const Clay_FloatingAttachPoints root_top_left = {
            .element = CLAY_ATTACH_POINT_LEFT_TOP,
            .parent = CLAY_ATTACH_POINT_LEFT_TOP};
        const float pointer = (float)theme->popup_pointer_size;
        const unsigned short border = state->sheet ? 0 : theme->popup_border_width;
        const float hit = FOCAL_CHEVRON_TOUCH_SIZE;
        float panel_width = width + border;
        if (panel_width > screen.width) panel_width = screen.width;
        float panel_x = screen.width - panel_width, panel_y = 0;
        float pointer_center = screen.height / 2.0f;
        float pointer_inset = 3.0f * pointer / 8.0f - theme->popup_window_back_gap;
        state->panel_height = screen.height;
        if (!state->sheet) {
            Clay_BoundingBox row = {0}, viewport = {0};
            if (!Focal_Layer_bounds(state->anchor, &row) ||
                !Focal_Layer_clipBounds(state->anchor, &viewport)) {
                if (state->presented) Focal_waitForLayout();
                return;
            }
            const float available = viewport.height - 2.0f * border;
            const unsigned int fit = available >= state->row_height ?
                (unsigned int)(available / state->row_height) : 1u;
            state->panel_height = (state->count < fit ? state->count : fit) *
                state->row_height + 2.0f * border;
            panel_x = viewport.x + viewport.width - panel_width + border;
            pointer_center = row.y + row.height / 2.0f;
            panel_y = pointer_center - state->panel_height / 2.0f;
            if (panel_y + state->panel_height > viewport.y + viewport.height)
                panel_y = viewport.y + viewport.height - state->panel_height;
            if (panel_y < viewport.y) panel_y = viewport.y;
            if (pointer_center < panel_y + pointer / 2.0f)
                pointer_center = panel_y + pointer / 2.0f;
            if (pointer_center > panel_y + state->panel_height - pointer / 2.0f)
                pointer_center = panel_y + state->panel_height - pointer / 2.0f;
            pointer_inset = -(float)theme->popup_pointer_gap;
        }
        const float pointer_x = panel_x - hit + pointer_inset + (hit - pointer) / 2.0f;
        const float pointer_y = pointer_center - hit / 2.0f;
        for (int focal__pres = Focal_Presentation_open(list_id, &style,
            &(struct Focal_PresentationProps){
            .presented = state->presented,
            .attach_to_root = 1,
            .attach_to = 0,
            .attach = root_top_left,
            .panel_offset = {panel_x, panel_y},
            .panel_size = {panel_width, state->panel_height},
            .panel_padding = {border, border, border, border},
            .panel_background = state->sheet ? theme->background : theme->popup_background,
            .panel_border = {.color = theme->popup_border,
                .width = CLAY_BORDER_ALL(border)},
            .anchor = state->sheet ? 0 : popup_pointer,
            .anchor_offset = {pointer_x, pointer_y},
            .anchor_size = state->sheet ? (Clay_Dimensions){0} :
                (Clay_Dimensions){hit, hit},
            .closed_offset = panel_width + pointer + theme->popup_pointer_gap,
            .underneath_id = state->underneath,
            .focus_id = state->list_id,
            .dismiss_direction = FOCAL_LEFT,
            .on_dismiss = dismissed,
            .on_dismissed = moved_out,
            .context = state,
            .observation_kind = state->sheet ? FOCAL_PUSH_WINDOW : FOCAL_PUSH_POPUP});
             focal__pres; focal__pres = (Focal_Presentation_close(), 0)) {
            option_list_body(state);
        }
        /* The keys follow the rows to the new page. */
        if (turned && state->presented) Focal_focus(state->list_id, state->list_id);
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

static int preview_quality_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    (void)context;
    static const struct Focal_Row rows[] = {
        {.label = {.utf8 = "FINE"}},
        {.label = {.utf8 = "NORMAL"}},
        {.label = {.utf8 = "FINE + RAW"}},
        {.label = {.utf8 = "NORMAL + RAW"}, .disabled = 1},
    };
    *out = rows[index];
    return 1;
}

FOCAL_PREVIEW("Image quality sheet",
              .description = "The option sheet shows a saved checkmark and a separate focus highlight on another choice.", .height = 435) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_OptionListSource source = {.row = preview_quality_row};
        static const struct Focal_Row title = {.label = {.utf8 = "IMAGE QUALITY"}};
        FOCAL_OPTION_LIST(.source = &source, .count = 4, .current = 0, .title = &title,
                          .focus = {.index = 1, .serial = 1}, .presented = 1);
    }
}

FOCAL_PREVIEW("Image quality popover",
              .description = "The compact option list opens beside the image quality row that anchors it.", .height = 360) {
    (void)props;
    SDK_PREVIEW_PAGE(.padding = {36, 36, 36, 36}) {
        static const struct Focal_OptionListSource source = {.row = preview_quality_row};
        FOCAL_LAYER(FOCAL_ID("quality anchor"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(258), CLAY_SIZING_FIXED(62)},
                       .padding = {16, 8, 0, 0}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = Focal_theme()->focus_bar,
        ) { SDK_PREVIEW_LABEL("IMAGE QUALITY"); }
        FOCAL_OPTION_LIST(.source = &source, .count = 4, .current = 0,
                          .anchor = FOCAL_ID("quality anchor").id, .presented = 1);
    }
}
#endif
