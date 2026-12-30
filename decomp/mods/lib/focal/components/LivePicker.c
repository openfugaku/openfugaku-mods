/* Shared live-view picker: transparent root, stock card, centered wheel. */
#include "LivePicker.h"
#include "KeyActionRow.h"
#include "components_internal.h"
#include "focal_scroll_view.h"
#include "x70_icons.h"

#include <stdint.h>
#include <string.h>

struct live_picker_state {
    struct Focal_LivePickerSource source;
    struct Focal_LivePickerDelegate delegate;
    void *context;
    struct Focal_Text title, name, description;
    struct Focal_FooterHint hints[FOCAL_HINTS];
    unsigned int hint_count, count;
    float pitch;
    struct Focal_RailChoices *rail;
    uint32_t id, scroll_id, list_id, card_id, back_id, subscreen_id, hint_id;
    int current;
    const struct Focal_PickerBox *box;
    struct Focal_FocusRequest focus;
    unsigned char opens, accent;
    unsigned char contrast_checkmark, recessed, marks;
};

/* The wheel with `marks`, measured on the stock X-T4's FILM SIMULATION, in the units of a 50 high row. */
enum {
    MARKS_PITCH = 50, MARKS_TRACK = 11, MARKS_STRIP = 56, MARKS_TILE = 44,
    MARKS_TICK_WIDTH = 9, MARKS_TICK_HEIGHT = 2, MARKS_OPENED_HEIGHT = 36,
};

static float marks_length(unsigned int length)
{
    return (float)(length * Focal_theme()->picker.pitch) / MARKS_PITCH;
}

static float strip_width(const struct live_picker_state *state)
{
    return state->marks ? marks_length(MARKS_STRIP) : (float)Focal_theme()->picker.strip_width;
}

enum {
    LIVE_PICKER_SCROLL_PART = 4,
    LIVE_PICKER_ROWS_PART = 5,
    LIVE_PICKER_CARD_PART = 6,
    LIVE_PICKER_BACK_PART = 7,
    LIVE_PICKER_SUBSCREEN_PART = 8,
    LIVE_PICKER_HINT_PART = 9,
};

uint32_t Focal_LivePicker_listID(uint32_t picker)
{
    return Focal_childID(picker, LIVE_PICKER_ROWS_PART);
}

unsigned int Focal_LivePicker_focused(uint32_t picker)
{
    return Focal__lazyFocused(picker, LIVE_PICKER_ROWS_PART);
}

int Focal_LivePicker_rows(uint32_t picker, struct Focal_LazyRows *out)
{
    return Focal__lazyRows(picker, LIVE_PICKER_ROWS_PART, out);
}

void Focal_LivePicker_scrollMetrics(uint32_t picker,
                                     struct Focal_ScrollMetrics *out)
{
    Focal__lazyScrollMetrics(picker, LIVE_PICKER_SCROLL_PART, out);
}

int Focal_LivePicker_scrollTo(uint32_t picker, float offset, int immediate,
                               uint32_t now_ms)
{
    return Focal__lazyScrollTo(picker, LIVE_PICKER_SCROLL_PART, offset,
                              immediate, now_ms);
}

static struct Focal_PickerOption picker_visual(const struct live_picker_state *state,
                                                unsigned int index)
{
    struct Focal_PickerOption option = {0};
    if (state->source.visual) state->source.visual(state->context, index, &option);
    else if (state->source.option) state->source.option(state->context, index, &option);
    return option;
}

static int can_focus(const void *context, uint32_t index)
{
    const struct live_picker_state *state = context;
    return !state->source.allowed || state->source.allowed(state->context, index);
}

static uint32_t row_key(const void *context, uint32_t index)
{
    const struct live_picker_state *state = context;
    const struct Focal_PickerOption option = picker_visual(state, index);
    const uint32_t source_key = state->source.key ?
        state->source.key(state->context, index) : index;
    const unsigned int visual[] = {option.artwork, option.artwork_width,
        option.artwork_height, option.paint_set, option.symbol, state->current == (int)index,
        (unsigned int)can_focus(state, index), state->accent, state->contrast_checkmark};
    uint32_t hash = Focal_LayerLayout_propsHash(visual, sizeof visual);
    if (state->rail) {
        const unsigned int focus = Focal_LazyList_focused(state->list_id, state->focus.index);
        if (index == focus || index + 1 == focus) {
            hash = Focal_childID(hash, Focal_LayerLayout_propsHash(state->rail, sizeof *state->rail));
            hash = Focal_childID(hash, index == focus ? 1u : 2u);
        }
    }
    if (!option.artwork && option.text_chip && option.name.utf8[0]) {
        hash = Focal_childID(hash,
            Focal_LayerLayout_propsHash(&option.name, sizeof option.name));
        if (option.fit_text_chip) hash = Focal_childID(hash, 1);
    }
    if (state->marks && index == Focal_LazyList_focused(state->list_id, state->focus.index))
        hash = Focal_childID(hash, 3u);
    return Focal_childID(source_key, hash);
}

static void picker_icon(unsigned int artwork, unsigned int paint_set,
                        float width, float height, Clay_Color color)
{
    CLAY(FOCAL_ID("stock-icon"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width),
                              CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                      .parent = CLAY_ATTACH_POINT_CENTER_CENTER}},
        .image = {.imageData = (void *)(uintptr_t)artwork},
        .backgroundColor = color,
        .userData = (void *)(uintptr_t)paint_set,
    }) {}
}

static void picker_chip(const struct live_picker_state *state, const struct Focal_PickerOption *option,
                        unsigned int index)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int inverted = state->marks &&
        index == Focal_LazyList_focused(state->list_id, state->focus.index);
    const Clay_Color color = inverted ? theme->picker.name_text :
        can_focus(state, index) ? theme->text : theme->text_disabled;
    const unsigned int height = option->symbol ? theme->picker.symbol_height : theme->picker.icon_height;
    const unsigned int width = option->symbol ? theme->picker.symbol_width : option->artwork_height ?
        (option->artwork_width * height + option->artwork_height / 2u) /
            option->artwork_height : 0;
    CLAY(FOCAL_ID("icon-row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .interactive = true,
    }) {
        if (!state->marks) CLAY(FOCAL_ID("check-lane"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->picker.check_lane_width),
                                  CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            if (state->current == (int)index)
                FOCAL_CHECKMARK(.text_size = theme->picker.name_size,
                                .accent = state->accent,
                                .tone = state->contrast_checkmark ? FOCAL_CHECKMARK_CONTRAST :
                                    FOCAL_CHECKMARK_ACCENT);
        }
        if (option->artwork)
            picker_icon(option->artwork, option->paint_set, width, height, color);
        else if (option->text_chip && option->name.utf8[0]) CLAY(FOCAL_ID("stock-text"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            const Clay_String name = Focal_modelString(&option->name);
            uint16_t size = theme->picker.description_size;
            if (option->fit_text_chip) {
                const float available = strip_width(state) -
                    (state->marks ? 0.0f : (float)theme->picker.check_lane_width) - 4.0f;
                Clay_TextElementConfig text = {.fontSize = size, .wrapMode = CLAY_TEXT_WRAP_NONE};
                const float measured = Focal_measureText((Clay_StringSlice){
                    .chars = name.chars, .baseChars = name.chars, .length = name.length}, &text).width;
                if (available > 0 && measured > available)
                    size = (uint16_t)(size * available / measured);
            }
            CLAY_TEXT(Focal_text(name.chars, (unsigned int)name.length), CLAY_TEXT_CONFIG({
                .fontSize = size, .textColor = color, .wrapMode = CLAY_TEXT_WRAP_NONE,
            }));
        }
    }
}

static void picker_text(const struct Focal_Text *text, unsigned int size,
                        Clay_Color color, unsigned int spacing, unsigned int font,
                        unsigned int line_height)
{
    Clay_String value = Focal_modelString(text);
    int32_t first = 0;
    for (int32_t i = 0; i <= value.length; ++i) {
        if (i < value.length && value.chars[i] != '\n') continue;
        if (i > first) {
            Clay_String line = {.chars = value.chars + first, .length = i - first};
            line = Focal_text(line.chars, (unsigned int)line.length);
            CLAY_TEXT(line, CLAY_TEXT_CONFIG({
                .fontSize = size, .textColor = color, .letterSpacing = spacing,
                .fontId = font, .wrapMode = CLAY_TEXT_WRAP_WORDS,
                .lineHeight = line_height,
            }));
        }
        first = i + 1;
    }
}

/* The glyphs of a picker_text not shown yet. */
static void picker_text_prefetch(const struct Focal_Text *text, unsigned int size, unsigned int font)
{
    const Clay_TextElementConfig config = {.fontSize = (uint16_t)size, .fontId = (uint16_t)font};
    for (const char *line = text->utf8; *line; line += *line == '\n') {
        int32_t length = 0;
        while (line[length] && line[length] != '\n') ++length;
        Focal_prefetchText((Clay_StringSlice){.chars = line, .length = length}, &config);
        line += length;
    }
}

/* The next step's frame holds for card text the atlas lacks, which stops the
 * wheel's glide: ask for the neighbors' cards while this one shows. */
static void card_prefetch(const struct live_picker_state *state)
{
    const struct Focal_PickerStyle *style = &Focal_theme()->picker;
    const unsigned int focus = Focal_LazyList_focused(state->list_id, state->focus.index);
    if (state->count < 2 || focus >= state->count) return;
    const unsigned int next[] = {focus + 1 < state->count ? focus + 1 : 0,
                                 (focus ? focus : state->count) - 1};
    for (unsigned int i = 0; i < 2; ++i) {
        struct Focal_PickerOption option = {0};
        state->source.option(state->context, next[i], &option);
        picker_text_prefetch(&option.name, style->name_size, style->name_font);
        picker_text_prefetch(&option.description, style->description_size, 0);
    }
}

static void rail_cell(const struct live_picker_state *state,
                      const struct Focal_PickerOption *option, unsigned int index, int current)
{
    const struct Focal_RailChoices *choices = state->rail;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_PickerStyle *style = &theme->picker;
    const unsigned int focus = Focal_LazyList_focused(state->list_id, state->focus.index);
    const int active = index == focus;
    /* Proportions of the 900-wide X100VI DRIVE overlay. */
    const float scale = Focal_screenSize().width / 900.0f;
    const float unit = state->pitch;
    const float height = unit < style->symbol_height ? unit : style->symbol_height;
    const float width = height * style->symbol_width / style->symbol_height;
    const float badge = unit * style->icon_height / style->pitch;
    const Clay_Color paper = style->name_background, ink = style->name_text;
    CLAY(FOCAL_ID("rail-row"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .interactive = true,
    }) {
        CLAY(FOCAL_ID("symbol"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(83 * scale), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = active ? paper : style->rail_background,
            .border = {.color = Focal_Theme_accent(theme, state->accent),
                       .width = {.left = current ? theme->accent_width : 0}},
        }) {
            if (option->artwork)
                picker_icon(option->artwork, option->paint_set,
                            option->symbol ? width : badge, option->symbol ? height : badge,
                            active ? ink : can_focus(state, index) ? theme->text : theme->text_disabled);
        }
        CLAY(FOCAL_ID("band"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = active ? (choices->count ? style->rail_choices : paper) : (Clay_Color){0},
        }) {
            if (active && !choices->count)
                picker_text(&option->name, style->name_size, ink,
                            style->name_tracking, style->rail_font, 0);
            if (active) for (unsigned int i = 0; i < choices->count; ++i) {
                const int selected = i == choices->selected;
                const Clay_Color color = selected ? ink : theme->text;
                FOCAL_KEYED(i) {
                    CLAY(FOCAL_ID("choice"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(unit * (choices->count > 5 ? 2.2f : 2.5f)), CLAY_SIZING_GROW(0)},
                                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                        .backgroundColor = selected ? paper : (Clay_Color){0},
                    }) {
                        if (choices->items[i].artwork)
                            picker_icon(choices->items[i].artwork, 0, width, height, color);
                        else {
                            struct Focal_Text label;
                            Focal_textSet(&label, choices->items[i].label);
                            picker_text(&label, style->description_size, color,
                                        style->description_tracking, style->rail_font, 0);
                        }
                    }
                }
            }
            if (choices->count && index + 1 == focus) {
                CLAY(FOCAL_ID("choice-title"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(590 * scale), CLAY_SIZING_GROW(0)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                    .backgroundColor = style->rail_title,
                }) {
                    struct Focal_Text title;
                    Focal_textSet(&title, choices->title);
                    picker_text(&title, style->name_size, ink,
                                style->name_tracking, style->rail_font, 0);
                }
            }
        }
    }
}

static void picker_row(const void *data)
{
    const struct Focal_LazyRow *cell = data;
    const struct live_picker_state *state = cell->context;
    const struct Focal_PickerOption option = picker_visual(state, cell->index);
    FOCAL_COMPONENT(LivePickerRow) {
        FOCAL_KEYED(cell->index) {
            if (state->rail)
                rail_cell(state, &option, cell->index, state->current == (int)cell->index);
            else picker_chip(state, &option, cell->index);
        }
    }
}

static float row_pitch(const void *context, uint32_t index)
{
    const struct live_picker_state *state = context;
    if (!state->rail) return state->pitch;
    /* Snap shared boundaries so fractional rows never expose live view between icons. */
    return (int)((index + 1) * state->pitch + 0.5f) - (int)(index * state->pitch + 0.5f);
}

static void focused(void *context, uint32_t index)
{
    struct live_picker_state *state = context;
    if (state->delegate.focused) state->delegate.focused(state->context, index);
}

static void selected(void *context, uint32_t index)
{
    struct live_picker_state *state = context;
    if (state->delegate.selected) state->delegate.selected(state->context, index);
}

static void rows_changed(void *context, const struct Focal_LazyRows *rows)
{
    struct live_picker_state *state = context;
    if (state->delegate.rows) state->delegate.rows(state->context, rows);
}

static void hint_selected(void *context, unsigned int index)
{
    struct live_picker_state *state = context;
    if (state->delegate.hint_selected)
        state->delegate.hint_selected(state->context, index);
}

static void picker_focus(const void *data)
{
    const struct Focal_LazyDecoration *decoration = data;
    const struct Focal_Theme *theme = Focal_theme();
    (void)decoration;
    FOCAL_COMPONENT(LivePickerFocus) {
        CLAY(FOCAL_ID("focus"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .backgroundColor = theme->picker_focus,
        }) {}
    }
}

/* The focus of a wheel with `marks`: a white tile, a little lower than its row. */
static void picker_tile(const void *data)
{
    (void)data;
    const float inset = marks_length(MARKS_PITCH - MARKS_TILE) / 2.0f;
    FOCAL_COMPONENT(LivePickerTile) {
        CLAY(FOCAL_ID("tile"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {.top = (uint16_t)inset, .bottom = (uint16_t)inset}},
        }) {
            CLAY(FOCAL_ID("focus"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                .backgroundColor = {255, 255, 255, 255},
            }) {}
        }
    }
}

/* The track of a wheel with `marks`: solid along the options, a mark at each. */
static void picker_marks(const struct live_picker_state *state, int opened_on, float height)
{
    const float pitch = state->pitch, width = marks_length(MARKS_TRACK);
    const int at = (int)Focal_LazyList_focused(state->list_id, state->focus.index), count = (int)state->count;
    const Clay_Color white = {255, 255, 255, 255};
    float top = height / 2.0f - ((float)at + 0.5f) * pitch, bottom = top + (float)count * pitch;
    if (top < 0) top = 0;
    if (bottom > height) bottom = height;
    CLAY(FOCAL_ID("track-options"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(bottom - top)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {.y = top}},
        .backgroundColor = {0, 0, 0, 255},
    }) {}
    for (int i = -5; i <= 5; ++i) {
        const int option = at + i, opened = option == opened_on;
        const float center = height / 2.0f + (float)i * pitch;
        const float mark = marks_length(opened ? MARKS_OPENED_HEIGHT : MARKS_TICK_HEIGHT);
        if (option < 0 || option >= count || (!i && !opened) ||
            center < mark / 2.0f || center + mark / 2.0f > height) continue;
        CLAY(FOCAL_IDI("track-tick", i + 5), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(opened ? width : marks_length(MARKS_TICK_WIDTH)),
                                  CLAY_SIZING_FIXED(mark)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {.y = center - mark / 2.0f}},
            .backgroundColor = white,
        }) {}
    }
}

/* The parts of a Focal_PickerBox, measured on the X-E5's pictures. */
enum {
    BOX_WIDTH = 360,    /* theirs is 280, with a narrower font */
    BOX_TEXT_LEFT = 20, BOX_STRIPE = 14, BOX_HEIGHT = 68, BOX_SIDE = 14,
    BOX_BASE = 10,      /* below the body, whose middle is the wheel's */
    BOX_SLANT = 42, BOX_SLANT_LINE = 14, BOX_BLEND = 5,
    BOX_SIDE_PIECE = 1000,
};

/* A box's parts meet on whole pixels. */
static int box_pixels(unsigned int length) { return (int)(marks_length(length) + 0.5f); }

static Clay_Color box_color(unsigned int color)
{
    return (Clay_Color){(float)(color >> 16 & 255u), (float)(color >> 8 & 255u), (float)(color & 255u), 255};
}

/* `index`: the piece's own number within the card. */
static void box_piece(uint32_t index, float width, float height, Clay_Color color)
{
    CLAY(FOCAL_IDI("box-piece", index), {
        .layout = {.sizing = {width > 0 ? CLAY_SIZING_FIXED(width) : CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}},
        .backgroundColor = color,
    }) {}
}

static Clay_Color stripe_color(const struct Focal_PickerBox *box, unsigned int at)
{
    unsigned int i = 0;
    while (i + 1 < 3 && box->stripe[i + 1].color && at >= box->stripe[i + 1].at) ++i;
    Clay_Color color = box_color(box->stripe[i].color);
    if (i + 1 < 3 && box->stripe[i + 1].color && at > box->stripe[i].at) {
        const Clay_Color next = box_color(box->stripe[i + 1].color);
        const float share = (float)(at - box->stripe[i].at) / (float)(box->stripe[i + 1].at - box->stripe[i].at);
        color.r += (next.r - color.r) * share;
        color.g += (next.g - color.g) * share;
        color.b += (next.b - color.b) * share;
    }
    return color;
}

static void box_stripe(const struct Focal_PickerBox *box)
{
    const int height = box_pixels(BOX_STRIPE);
    CLAY(FOCAL_ID("box-stripe"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}},
        .backgroundColor = stripe_color(box, BOX_WIDTH),
    }) {
        if (box->slant) {
            /* The slant is as steep as two pixels to a row: a row of pixels at a time. */
            CLAY(FOCAL_ID("box-slant"), {.layout = {.layoutDirection = CLAY_TOP_TO_BOTTOM}}) {
                for (int y = 0; y < height; ++y) CLAY(FOCAL_IDI("box-slant-row", (uint32_t)y), {
                    .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(1)}},
                }) {
                    const int white = box_pixels(BOX_SLANT - BOX_SLANT_LINE) * (2 * (height - y) - 1) / (2 * height);
                    if (white > 0) box_piece(2u * (uint32_t)y, (float)white, 1, box_color(box->corner));
                    box_piece(2u * (uint32_t)y + 1u, (float)box_pixels(BOX_SLANT_LINE), 1, box_color(box->slant));
                }
            }
        } else if (box->corner) {
            box_piece(0, (float)box_pixels(BOX_STRIPE), (float)height, box_color(box->corner));
        } else if (box->stripe[1].color) {
            /* A blend in steps too small to see; the parts of one color are one piece. */
            unsigned int from = box->stripe[0].at;
            if (from) box_piece(0, (float)box_pixels(from), (float)height, box_color(box->stripe[0].color));
            const unsigned int last = box->stripe[box->stripe[2].color ? 2 : 1].at;
            for (; from < last && from < BOX_WIDTH; from += BOX_BLEND)
                box_piece(from, (float)(box_pixels(from + BOX_BLEND) - box_pixels(from)), (float)height,
                          stripe_color(box, from + BOX_BLEND / 2u));
        }
    }
}

static unsigned int box_base_height(const struct Focal_PickerBox *box)
{
    return box->base[0].height + box->base[1].height + box->base[2].height;
}

/* A description comes in lines cut for a card as wide as they need; in a box's own width a sentence runs on. */
static void box_description(struct Focal_Text *text)
{
    char *to = text->utf8;
    for (const char *from = to; *from; ++from) {
        const int runs_on = *from == '\n' && from[1] >= 'a' && from[1] <= 'z';
        if (!runs_on) *to++ = *from;
        else if (to > text->utf8 && to[-1] != ' ') *to++ = ' ';
    }
    *to = 0;
}

/* The size of a name that keeps it on one line within `width`; its spacing shrinks with it. */
static unsigned int box_name_size(const struct Focal_Text *name, float width)
{
    const struct Focal_PickerStyle *style = &Focal_theme()->picker;
    const Clay_String text = Focal_modelString(name);
    Clay_TextElementConfig config = {.fontSize = style->name_size, .fontId = style->name_font,
                                     .letterSpacing = style->name_tracking, .wrapMode = CLAY_TEXT_WRAP_NONE};
    const float measured = Focal_measureText((Clay_StringSlice){
        .chars = text.chars, .baseChars = text.chars, .length = text.length}, &config).width;
    /* The spacing is in whole pixels: a pixel of the size less makes up for it. */
    return measured > width ? (unsigned int)(style->name_size * width / measured) - 1u : style->name_size;
}

/* The focused option's name on its box, in place of the card's plain one. */
static void picker_box(const struct live_picker_state *state)
{
    const struct Focal_PickerStyle *style = &Focal_theme()->picker;
    const struct Focal_PickerBox *box = state->box;
    const int side = box->side ? box_pixels(BOX_SIDE) : 0;
    const int body = box_pixels(BOX_HEIGHT) - box_pixels(BOX_STRIPE) - box_pixels(box_base_height(box));
    const unsigned int size = box_name_size(&state->name,
        (float)(box_pixels(BOX_WIDTH) - box_pixels(BOX_TEXT_LEFT) - style->name_padding_x));
    box_stripe(box);
    CLAY(FOCAL_ID("name"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(body)}},
        .backgroundColor = box_color(box->body),
    }) {
        if (side) box_piece(BOX_SIDE_PIECE, (float)side, (float)body, box_color(box->side));
        CLAY(FOCAL_ID("box-name"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .padding = {.left = (uint16_t)(box_pixels(BOX_TEXT_LEFT) - side), .right = style->name_padding_x},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            picker_text(&state->name, size, box_color(box->light_text ? 0xffffffu : 0u),
                        size * style->name_tracking / style->name_size, style->name_font, 0);
        }
    }
    for (unsigned int i = 0, top = 0; i < 3 && box->base[i].height; top += box->base[i++].height)
        CLAY(FOCAL_IDI("box-base", i), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(box_pixels(top + box->base[i].height) - box_pixels(top))}},
            .backgroundColor = box_color(box->base[i].color),
        }) {}
}

static void picker_back(const struct Focal_Theme *theme)
{
    const unsigned short size = theme->popup_pointer_size;
    CLAY(FOCAL_ID("back-chevron"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}},
    }) { FOCAL_FLOATING_CHEVRON(.direction = FOCAL_CHEVRON_BACK,
                                .style = FOCAL_CHEVRON_LIVE,
                                .z_index = FOCAL_ICON_SHADOW_Z); }
}

static int back_tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct live_picker_state *state = context;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && state->delegate.back)
        state->delegate.back(state->context);
    return 1;
}

static int opened_tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct live_picker_state *state = context;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED && state->delegate.opened)
        state->delegate.opened(state->context,
                               Focal_LazyList_focused(state->list_id, FOCAL_LAZY_NO_FOCUS));
    return 1;
}

/* The row card's well stays put while its options travel over it. Keep the
 * outline and recessed top edge in the same palette as the live track. */
Clay_ElementDeclaration Focal_PickerWell(float width, float height, int recessed)
{
    const struct Focal_Theme *theme = Focal_theme();
    const uint16_t edge = recessed ? 1u : 0u;
    return (Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .backgroundColor = theme->picker.strip_background,
        .border = {.color = theme->picker.track_background,
                   .width = {.top = edge, .bottom = edge}},
    };
}

static int picker_input(void *context, uint16_t layer, const struct Focal_Event *event)
{
    (void)layer;
    struct live_picker_state *state = context;
    unsigned int index = Focal_LazyList_focused(state->list_id, FOCAL_LAZY_NO_FOCUS);
    return index < state->count && state->delegate.input(state->context, index, event);
}

static void picker_list(struct live_picker_state *state, const struct Focal_LivePickerProps *props)
{
    const struct Focal_LazyListProps list = {
        .count = state->count,
        .row_length = row_pitch,
        .row = picker_row,
        .row_key = row_key,
        .focus_decoration = state->rail ? 0 : state->marks ? picker_tile : picker_focus,
        .can_focus = can_focus,
        .on_select = selected,
        .on_focus = focused,
        .on_rows = rows_changed,
        .context = state,
        .centered_focus = !state->rail,
        .row_reveal = state->rail != 0,
        .event_first = state->delegate.input ? picker_input : 0,
        .settle_pan = state->recessed,
        .wraps = 1,
        .tap_focuses_first = 1,
        .focus = state->focus,
    };
    (void)Focal_LazyList(
        ((Clay_ElementId){.id = state->list_id}), &list);
}

static void picker_content(struct live_picker_state *state,
                           const struct Focal_LivePickerProps *props)
{
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_Dimensions screen = Focal_screenSize();
    const float height = screen.height;
    const float pad = (height - (float)theme->picker.pitch) / 2.0f;
    const struct Focal_ScrollViewStyle scroll_style = {0};
    const float track_width = state->marks ? marks_length(MARKS_TRACK) : (float)theme->picker.track_width;
    /* The middle of a box's body is the wheel's; its back mark stands there too. */
    const float box_top = state->box ? (float)box_pixels(BOX_STRIPE) +
        (float)box_pixels(BOX_HEIGHT - BOX_STRIPE - BOX_BASE) / 2.0f : 0.0f;
    const float card_top = state->box ? (float)(int)(height / 2.0f - box_top) : pad;
    const Clay_ElementId picker = {.id = state->id};
    const Clay_ElementId card = {.id = state->card_id};

    CLAY(picker, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {
        struct Focal_Row title = {.label = state->title};
        CLAY(FOCAL_ID("title"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = -1},
        }) {
            FOCAL_POPUP_TITLE_BAR(.title = &title,
                                  .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
        }
        /* Stock puts the value notice in a 180 × 96 box at (270, 120) on
         * the 720 × 480 display. Its backing is already on the live image. */
        if (props->text_preview && state->name.utf8[0]) CLAY(FOCAL_ID("preview-value"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(screen.width * 0.25f),
                                  CLAY_SIZING_FIXED(height * 0.20f)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM,
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {.y = -height * 0.15f},
                         .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                          .parent = CLAY_ATTACH_POINT_CENTER_CENTER}},
        }) {
            picker_text(&state->name, theme->picker.name_size, theme->text,
                        theme->picker.name_tracking, theme->picker.name_font, 0);
        }
        CLAY(FOCAL_ID("card-space"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->picker.track_left),
                                  CLAY_SIZING_GROW(0)},
                       .padding = {.top = (uint16_t)card_top},
                       .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}},
        }) {
            CLAY(card, {
                .layout = {.sizing = {state->box ? CLAY_SIZING_FIXED(box_pixels(BOX_WIDTH)) :
                                          CLAY_SIZING_FIT(.max = theme->picker.card_max_width),
                                      CLAY_SIZING_FIT(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
            }) {
                if (state->box) picker_box(state);
                else CLAY(FOCAL_ID("name"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIT(.min = theme->picker.name_min_height)},
                               .padding = {theme->picker.name_padding_x,
                                           theme->picker.name_padding_x,
                                           theme->picker.name_padding_y,
                                           theme->picker.name_padding_y},
                               .layoutDirection = CLAY_TOP_TO_BOTTOM,
                               .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                    .backgroundColor = theme->picker.name_background,
                }) {
                    picker_text(&state->name, theme->picker.name_size,
                                theme->picker.name_text, theme->picker.name_tracking,
                                theme->picker.name_font, 0);
                }
                if (state->description.utf8[0]) {
                    CLAY(FOCAL_ID("description"), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                                   .padding = {state->box ? (uint16_t)box_pixels(BOX_TEXT_LEFT) :
                                                   theme->picker.description_padding_x,
                                               theme->picker.description_padding_x,
                                               theme->picker.description_padding_y,
                                               theme->picker.description_padding_y},
                                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
                        .backgroundColor = {255, 255, 255, 154},
                    }) {
                        picker_text(&state->description,
                            theme->picker.description_size, (Clay_Color){20, 20, 20, 255},
                            theme->picker.description_tracking, 0,
                            theme->picker.description_line_height);
                    }
                }
            }
        }
        CLAY(((Clay_ElementId){.id = state->back_id}), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE),
                                  CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                          .y = CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID,
                         .parentId = card.id,
                         .offset = {.x = (FOCAL_CHEVRON_TOUCH_SIZE - theme->popup_pointer_size) / 2.0f,
                                    .y = (state->box ? box_top : (float)theme->picker.pitch / 2.0f) -
                                         FOCAL_CHEVRON_TOUCH_SIZE / 2.0f},
                         .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_TOP}},
            .interactive = true,
        }) { picker_back(theme); }
        (void)Focal_Gesture_attach(state->back_id,
            FOCAL_GESTURE_TAP, 0, back_tapped, state);

        CLAY(FOCAL_ID("track"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(track_width), CLAY_SIZING_GROW(0)}},
            .backgroundColor = theme->picker.track_background,
        }) {
            if (state->marks) picker_marks(state, props->opened_on, height);
            else for (int i = -5; i <= 5; ++i) if (i) {
                CLAY(FOCAL_IDI("track-tick", i + 5), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(theme->picker.tick_width),
                                          CLAY_SIZING_FIXED(theme->picker.tick_height)}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                        .offset = {.x = theme->picker.tick_inset,
                                   .y = height / 2.0f + i * (float)theme->picker.pitch}},
                    .backgroundColor = theme->picker.track_tick,
                }) {}
            }
            CLAY(FOCAL_ID("center-mark"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(track_width),
                                      CLAY_SIZING_FIXED(theme->picker.mark_height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                    .offset = {.y = (height - theme->picker.mark_height) / 2.0f}},
                .backgroundColor = theme->accent_red,
            }) {}
        }

        CLAY(FOCAL_ID("wheel"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        }) {
            FOCAL_SCROLL_VIEW(((Clay_ElementId){.id = state->scroll_id}), &scroll_style,
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                CLAY(FOCAL_ID("top-space"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(pad)}},
                }) {}
                /* The strip moves with the rows. Keep the scroll damage
                 * height independent of the empty padding, and keep the
                 * available width for labels that paint beyond the well. */
                FOCAL_LAYER(FOCAL_ID("strip-paint"),
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
                ) {
                    CLAY(FOCAL_ID("strip"), Focal_PickerWell(strip_width(state),
                        state->count * (float)theme->picker.pitch, state->recessed)) {
                        picker_list(state, props);
                    }
                }
                CLAY(FOCAL_ID("bottom-space"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                          CLAY_SIZING_FIXED(pad)}},
                }) {}
                if (state->opens) {
                    Focal_ScrollView_endContent();
                    FOCAL_LAYER(((Clay_ElementId){.id = state->subscreen_id}),
                        .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE),
                                             CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE)},
                                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                      .y = CLAY_ALIGN_Y_CENTER}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                            .zIndex = 1,
                            .offset = {.x = strip_width(state) +
                                             theme->live_chevron_gap -
                                             (FOCAL_CHEVRON_TOUCH_SIZE -
                                              theme->popup_pointer_size) / 2.0f,
                                       .y = pad + ((float)theme->picker.pitch -
                                                   FOCAL_CHEVRON_TOUCH_SIZE) / 2.0f}},
                        .interactive = true) {
                        CLAY(FOCAL_ID("subscreen-chevron"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->popup_pointer_size),
                                                 CLAY_SIZING_FIXED(theme->popup_pointer_size)}},
                        }) { FOCAL_FLOATING_CHEVRON(
                            .direction = FOCAL_CHEVRON_FORWARD,
                            .style = FOCAL_CHEVRON_LIVE,
                            .z_index = FOCAL_ICON_SHADOW_Z); }
                    }
                    (void)Focal_Gesture_attach(state->subscreen_id,
                        FOCAL_GESTURE_TAP, 0, opened_tapped, state);
                }
            }
        }
        const struct Focal_KeyActionRowDelegate hints_delegate = {
            .selected = hint_selected,
        };
        FOCAL_KEY_ACTION_ROW(
            .id = state->hint_id,
            .hints = state->hints,
            .count = state->hint_count,
            .placement = FOCAL_KEY_ACTION_PICKER,
            .anchor = state->id,
            .delegate = &hints_delegate,
            .context = state,
        );
    }
}

void Focal_LivePicker(struct Focal_LivePickerProps props)
{
    FOCAL_COMPONENT(LivePicker) {
        struct live_picker_state local = {0};
        struct live_picker_state *state = Focal_hasContext() ?
            FOCAL_STATE(struct live_picker_state) : &local;
        if (!state || !props.source || !props.source->option) return;
        state->source = *props.source;
        state->delegate = props.delegate ? *props.delegate :
            (struct Focal_LivePickerDelegate){0};
        state->context = props.context;
        state->title = props.title;
        state->name = props.name;
        state->description = props.description;
        state->hint_count = props.hint_count < FOCAL_HINTS ?
            props.hint_count : FOCAL_HINTS;
        memset(state->hints, 0, sizeof state->hints);
        if (props.hints && state->hint_count)
            memcpy(state->hints, props.hints,
                   state->hint_count * sizeof state->hints[0]);
        state->count = props.count;
        state->current = props.current;
        state->focus = props.focus;
        state->opens = props.opens;
        state->accent = props.accent;
        state->contrast_checkmark = props.contrast_checkmark;
        state->recessed = props.recessed;
        state->marks = props.marks;
        state->box = props.box;
        if (state->box) box_description(&state->description);
        const Clay_ElementId picker_id = props.id ?
            (Clay_ElementId){.id = props.id} : FOCAL_ID("picker");
        state->id = picker_id.id;
        state->scroll_id = Focal_childID(state->id, LIVE_PICKER_SCROLL_PART);
        state->list_id = Focal_LivePicker_listID(state->id);
        state->card_id = Focal_childID(state->id, LIVE_PICKER_CARD_PART);
        state->back_id = Focal_childID(state->id, LIVE_PICKER_BACK_PART);
        state->subscreen_id = Focal_childID(state->id, LIVE_PICKER_SUBSCREEN_PART);
        state->hint_id = Focal_childID(state->id, LIVE_PICKER_HINT_PART);
        state->pitch = Focal_theme()->picker.pitch;
        state->rail = 0;
        if (props.rail) {
            state->rail = FOCAL_STATE(struct Focal_RailChoices);
            if (!state->rail) return;
            *state->rail = *props.rail;
            /* Keep a full set of still modes visible on smaller displays. */
            const float fit = Focal_screenSize().height / (state->count > 13 ? 13 : state->count ? state->count : 1);
            if (fit < state->pitch) state->pitch = fit;
            const struct Focal_ScrollViewStyle style = {0};
            FOCAL_SCROLL_VIEW(((Clay_ElementId){.id = state->scroll_id}), &style,
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                picker_list(state, &props);
            }
        } else {
            picker_content(state, &props);
            card_prefetch(state);
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

static void preview_shooting_mode(const void *context, uint32_t index, struct Focal_PickerOption *out)
{
    (void)context;
    static const struct Focal_PickerOption modes[] = {
        {.name = {.utf8 = "SHOOTING"}, .description = {.utf8 = "Adjust still photography settings."},
         .artwork = X70_ICON_CAMERA, .artwork_width = 24, .artwork_height = 24},
        {.name = {.utf8 = "PLAYBACK"}, .description = {.utf8 = "Review the photos on the SD card."},
         .artwork = X70_ICON_PLAYBACK, .artwork_width = 24, .artwork_height = 24},
        {.name = {.utf8 = "SET-UP"}, .description = {.utf8 = "Adjust camera preferences."},
         .artwork = X70_ICON_WRENCH, .artwork_width = 24, .artwork_height = 24},
    };
    *out = modes[index];
}

static unsigned int preview_mode = 1;

static void preview_mode_focused(void *context, unsigned int index)
{
    (void)context;
    if (preview_mode == index) return;
    preview_mode = index;
    Focal_invalidateCurrent();
}

FOCAL_PREVIEW("Browse camera modes",
              .description = "Move through the wheel with arrow keys or taps to read about each camera mode.", .height = 480) {
    (void)props;
    static const struct Focal_LivePickerSource source = {.option = preview_shooting_mode};
    static const struct Focal_LivePickerDelegate delegate = {.focused = preview_mode_focused};
    struct Focal_PickerOption option;
    preview_shooting_mode(0, preview_mode, &option);
    SDK_PREVIEW_PAGE() {
        FOCAL_LIVE_PICKER(.source = &source, .delegate = &delegate, .count = 3, .current = 1,
                          .focus = {.index = preview_mode, .serial = 1},
                          .title = {.utf8 = "CAMERA MODE"}, .name = option.name,
                          .description = option.description, .accent = FOCAL_ACCENT_GREEN);
    }
}
#endif
