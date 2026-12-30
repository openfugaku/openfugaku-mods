#include "TabRail.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_layer_gl.h"
#include "focal_menu_tabs.h"
#include "x70_glyphs.h"

static const char *const tab_number_text[17] = {
    "", "1", "2", "3", "4", "5", "6", "7", "8",
    "9", "10", "11", "12", "13", "14", "15", "16",
};

static unsigned int section(const struct Focal_TabRailProps *props, unsigned int index)
{
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    if (props->my_menu_tab == index + 1u) return FOCAL_ACCENT_MY_MENU;
#endif
    enum Focal_AssetRole role = props->tabs[index];
    if ((role >= FOCAL_ASSET_TAB_SETUP_1 && role <= FOCAL_ASSET_TAB_SETUP_3) ||
        role == FOCAL_ASSET_TAB_SETUP || role == FOCAL_ASSET_TAB_NETWORK)
        return FOCAL_ACCENT_BLUE;
    if ((role >= FOCAL_ASSET_TAB_PLAYBACK_1 && role <= FOCAL_ASSET_TAB_PLAYBACK_3) ||
        role == FOCAL_ASSET_TAB_PLAYBACK)
        return FOCAL_ACCENT_GREEN;
    return FOCAL_ACCENT_RED;
}

static Clay_Color strip_color(unsigned int kind, const struct Focal_Theme *theme)
{
    return kind == FOCAL_ACCENT_MY_MENU ? theme->tab_strip_my_menu :
        kind == FOCAL_ACCENT_BLUE ? theme->tab_strip_blue :
        kind == FOCAL_ACCENT_GREEN ? theme->tab_strip_green : theme->tab_strip_red;
}

static void strip(Clay_ElementId id, Clay_Color color, const struct Focal_Theme *theme)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(theme->tab_separator_width), CLAY_SIZING_GROW(0)}},
        .backgroundColor = color,
    }) {}
}

uint32_t Focal_TabRail_member(uint32_t rail, unsigned int index)
{
    return Focal_childID(rail, index);
}

struct tab_input {
    const struct Focal_TabRailDelegate *delegate;
    void *context;
    uint32_t rail;
    unsigned int count;
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    uint32_t prefetched; /* the marks and sizes last queued (rail_prefetch) */
#endif
};

static unsigned int member_index(const struct tab_input *state, uint32_t member)
{
    unsigned int index = 0;
    while (index < state->count && Focal_TabRail_member(state->rail, index) != member) ++index;
    return index;
}

static void focused(void *context, uint32_t member)
{
    const struct tab_input *state = context;
    unsigned int index = member_index(state, member);
    if (index < state->count && state->delegate->focused)
        state->delegate->focused(state->context, index);
}

static int leave(void *context, uint8_t direction)
{
    const struct tab_input *state = context;
    return state->delegate->leave && state->delegate->leave(state->context, direction);
}

static void selected(void *context, uint32_t member)
{
    const struct tab_input *state = context;
    unsigned int index = member_index(state, member);
    if (index < state->count && state->delegate->selected)
        state->delegate->selected(state->context, index);
}

struct tab_artwork {
    Clay_Color ink, background;
    Clay_Dimensions digit;
    unsigned int id, number, icon_size, digit_size, gap, width, height;
    unsigned int glyph;
    unsigned int my_menu, my_menu_font, profile_size;
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    unsigned int stock_glyph, stock_glyph_size;
    Clay_Color behind;
    Clay_Dimensions stock_glyph_measure;
    unsigned int page, pages;
    Clay_Color page_mark;
#endif
};

#ifndef FM_XPP_NATIVE_FOCAL_MENU
/* The chosen tab's screens on its box (Focal_TabRailProps.page_marks), as
 * the X-E5's stock rail draws them: a column at the box's right edge, the
 * screen shown a mark twice as wide and tall as the others, in the accent,
 * the others small squares in a dark gray. Sizes follow the tab's height
 * (stock's: 18 by 17 and 9 by 9 pixels, 12 apart, in a 54-pixel tab). */
static void page_marks(const struct tab_artwork *artwork, unsigned int tab_height)
{
    const unsigned int unit = (tab_height + 3u) / 6u;
    const unsigned int large = 2u * unit, gap = (unit + 1u) / 3u;
    if (artwork->pages < 2u) return;
    CLAY(FOCAL_ID("page-marks"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(large), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = (uint16_t)gap,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 3,
                     .offset = {-(float)(unit / 2u), 1.0f},
                     .attachPoints = {.element = CLAY_ATTACH_POINT_RIGHT_TOP,
                                      .parent = CLAY_ATTACH_POINT_RIGHT_TOP}},
    }) {
        for (unsigned int index = 0; index < artwork->pages && index < FOCAL_TABS; ++index) {
            const int shown = index == artwork->page;
            CLAY(FOCAL_IDI("page-mark", index), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(shown ? large : unit),
                                      CLAY_SIZING_FIXED(shown ? large - 1u : unit)}},
                .backgroundColor = shown ? artwork->page_mark : (Clay_Color){55, 55, 55, 255},
            }) {}
        }
    }
}
#endif

#ifndef FM_XPP_NATIVE_FOCAL_MENU
static void my_menu_text(Clay_ElementId id, unsigned int width, Clay_String text,
                         Clay_TextElementConfig style)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_GROW(0)}},
    }) {
        /* Profile pictograms can be wider than a digit. Center their ink
         * around the slot without widening the group or moving the label. */
        CLAY(FOCAL_IDI("slot-text", id.id), {
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 2,
                         .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                          .parent = CLAY_ATTACH_POINT_CENTER_CENTER}},
        }) {
            CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = style.fontSize, .fontId = style.fontId,
                .textColor = style.textColor, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}
#endif

/* A dimmed tab's ink: the tab's ink as much darker as the theme's disabled
 * text is than its text. */
static Clay_Color dimmed_ink(const struct Focal_Theme *theme, Clay_Color ink)
{
    const Clay_Color full = theme->text, low = theme->text_disabled;
    return (Clay_Color){
        full.r > 0.0f ? ink.r * low.r / full.r : low.r,
        full.g > 0.0f ? ink.g * low.g / full.g : low.g,
        full.b > 0.0f ? ink.b * low.b / full.b : low.b,
        ink.a,
    };
}

/* A stock tab's pictogram: the glyph is a filled cell with the artwork cut
 * out, so the cell is drawn in the ink and the glyph in the color behind it
 * (the band, or the selected box). The fill stays a little inside the cell's
 * edge, so its antialiased rim leaves no outline. */
static void rail_glyph(unsigned int size, Clay_Color ink, Clay_Color behind,
                       unsigned int glyph, int solid)
{
    const unsigned int box = (size * 26u + 15u) / 30u;
    const unsigned int inset = 2u + box / 16u;
    const unsigned int fill = box > inset ? box - inset : box;
    char *text;
    int length;
    if (!glyph) return;
    text = Focal_layoutText(5);
    length = text ? x70_utf8_encode(text, glyph) : 0;
    if (solid) {
        if (length) CLAY_TEXT(((Clay_String){.chars = text, .length = length}),
            CLAY_TEXT_CONFIG({.fontSize = size, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        return;
    }
    CLAY(FOCAL_ID("stock-rail-glyph"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(fill), CLAY_SIZING_FIXED(fill)}},
        .backgroundColor = ink,
    }) {
        CLAY(FOCAL_ID("stock-rail-cutout"), {
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 2,
                         .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                          .parent = CLAY_ATTACH_POINT_CENTER_CENTER}},
        }) {
            if (length) CLAY_TEXT(((Clay_String){.length = length, .chars = text}),
                CLAY_TEXT_CONFIG({.fontSize = size, .textColor = behind,
                                  .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
}

struct tab_state {
    uint32_t artwork, revision, pending_artwork, pending_revision;
    unsigned int valid, pending;
};

static void tab(const struct Focal_TabRailProps *props, unsigned int index,
                uint32_t rail)
{
    FOCAL_COMPONENT(TabRailTab) {
    /* Every tab's slot takes focus and taps, so focus moves between tabs of
     * one size; a tab without artwork shows an empty box. */
    const struct Focal_Theme *theme = Focal_theme();
    struct Focal_ResolvedAsset asset = {0};
    /* A tab icon with its number, or alone when it has none (a body whose
     * tabs are told apart by their icons). */
    int art = Focal__resolveAsset(theme, props->tabs[index], &asset) &&
        asset.kind == FOCAL_ASSET_KIND_TAB_ICON &&
        asset.tab_number < sizeof tab_number_text / sizeof tab_number_text[0];
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    const int dimmed = props->tab_dimmed[index] != 0;
#else
    const int dimmed = 0;
#endif
    int selected = index == props->tab;
    int rail_focused = props->focus_scope == FOCAL_FOCUS_SCOPE_TABS;
    unsigned int kind = section(props, index);
    unsigned int scale = selected ? theme->tab_selected_scale_percent : 100u;
    unsigned int icon_size = kind == FOCAL_ACCENT_BLUE ? theme->tab_setup_size :
        kind == FOCAL_ACCENT_GREEN ? theme->tab_playback_size : theme->tab_camera_size;
    icon_size = (icon_size * scale + 50u) / 100u;
    unsigned int digit_size = (theme->tab_digit_size * scale + 50u) / 100u;
    unsigned int gap = (theme->tab_gap * scale + 50u) / 100u;
    Clay_Color ink = selected ? (rail_focused ? theme->tab_box_ink_focused : theme->tab_box_ink) :
        (rail_focused ? theme->tab_ink_focused : theme->tab_ink);
    if (dimmed) ink = dimmed_ink(theme, ink);
    struct tab_artwork artwork = {
        .ink = ink,
        .background = selected ? (rail_focused ? Focal_Theme_accent(theme, kind) : theme->tab_selected) :
            (Clay_Color){0},
        .id = art ? asset.id : 0, .number = art ? asset.tab_number : 0,
#ifdef FM_XPP_NATIVE_FOCAL_MENU
        .glyph = asset.kind == FOCAL_ASSET_KIND_GLYPH ? asset.id : 0,
#else
        .my_menu = kind == FOCAL_ACCENT_MY_MENU,
        .my_menu_font = X70_FONT_CONDENSED(FOCAL_LAYER_GL_FONT_HEAVY,
            X70_FONT_CONDENSE_PERCENT(theme->tab_my_menu_width_percent)),
        .profile_size = (digit_size * theme->tab_profile_glyph_scale_percent + 50u) / 100u,
        .glyph = kind == FOCAL_ACCENT_MY_MENU && !props->tab_glyph[index] ? props->my_menu_glyph : 0,
        .stock_glyph = props->tab_glyph[index],
        .behind = selected ? (rail_focused ? Focal_Theme_accent(theme, kind) : theme->tab_selected) :
            rail_focused ? theme->rail_focused : theme->rail,
        .page = selected && props->page_marks ? props->page : 0u,
        .pages = selected && props->page_marks ? props->pages : 0u,
        .page_mark = selected && props->page_marks ?
            (rail_focused ? theme->tab_box_ink_focused : Focal_Theme_accent(theme, kind)) : (Clay_Color){0},
#endif
        .icon_size = icon_size, .digit_size = digit_size, .gap = gap,
        .width = selected ? theme->tab_box_width : theme->rail_width,
        .height = theme->tab_height + (selected ? theme->tab_box_overhang * (index ? 2u : 1u) : 0u),
    };
#ifndef FM_XPP_NATIVE_FOCAL_MENU
    /* The body's own tab mark in place of the icon (and of MY's label). */
    if (artwork.stock_glyph) {
        char mark[4];
        Clay_TextElementConfig mark_style = {.fontSize = (uint16_t)((icon_size * 3u + 1u) / 2u),
            .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE};
        artwork.id = artwork.number = 0;
        artwork.my_menu = 0;
        artwork.stock_glyph_size = mark_style.fontSize;
        /* Measured into the key, as the digit is: the mark's metrics come
         * with its glyph, after the first layout that asked for it. */
        artwork.stock_glyph_measure = Focal_measureText((Clay_StringSlice){.chars = mark,
            .length = (int32_t)x70_utf8_encode(mark, artwork.stock_glyph)}, &mark_style);
    }
#endif
    Clay_TextElementConfig digit = {.fontSize = digit_size, .textColor = ink,
        .wrapMode = CLAY_TEXT_WRAP_NONE};
    /* Re-measure even a retained digit: a locale or font change can replace
     * its metrics without changing the theme pointer or its paint colors. */
    const int has_digit_slot = (art && asset.tab_number) || (artwork.my_menu && artwork.glyph);
    if (has_digit_slot) {
        const unsigned int number = art && asset.tab_number ? asset.tab_number : 1u;
        artwork.digit = Focal_measureText((Clay_StringSlice){
            .chars = tab_number_text[number], .length = number < 10u ? 1 : 2}, &digit);
    }
    const int measured = !has_digit_slot ||
        (artwork.digit.width > 0 && artwork.digit.height > 0);
    const uint32_t key = Focal_LayerLayout_propsHash(&artwork, sizeof artwork);
    const Clay_ElementId layer = FOCAL_ID("tab");
    struct tab_state *state = Focal_hasContext() ? FOCAL_STATE(struct tab_state) : 0;
    const uint32_t revision = state ? Focal_Layer_contentRevision(layer.id) : 0;
    if (state && state->pending) {
        /* A failed pass keeps the old list. Accept its attempted key only
         * after the layer actually commits different content. */
        if (revision && revision != state->pending_revision) {
            state->artwork = state->pending_artwork;
            state->revision = revision;
            state->valid = 1;
        }
        state->pending = 0;
    }
    const int retained = state && state->valid && measured && !Focal_measureEstimated() &&
        state->artwork == key && revision && revision == state->revision;
    if (state && !retained) {
        state->pending_artwork = key;
        state->pending_revision = revision;
        state->pending = measured && !Focal_measureEstimated();
    }
    Clay_ElementId slot = {.id = Focal_TabRail_member(rail, index)};
    const Clay_ElementDeclaration box = {
        .layout = {
            .sizing = {CLAY_SIZING_FIXED(artwork.width), CLAY_SIZING_FIXED(artwork.height)},
            .layoutDirection = CLAY_LEFT_TO_RIGHT,
            .childGap = artwork.gap,
            .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER},
#ifndef FM_XPP_NATIVE_FOCAL_MENU
            /* The page marks take the box's right; the mark centers in the rest. */
            .padding = {.right = (uint16_t)(artwork.pages > 1u ? 3u * ((theme->tab_height + 3u) / 6u) : 0u)},
#endif
        },
        .floating = {.parentId = slot.id,
            .offset = {.y = selected && index ? -(float)theme->tab_box_overhang : 0},
            .zIndex = selected ? 1 : 0,
            .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID},
        .backgroundColor = artwork.background,
    };
    CLAY(slot, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->tab_height)},
            .layoutDirection = CLAY_LEFT_TO_RIGHT},
        .interactive = !dimmed,
        .focusable = !dimmed,
    }) {
        /* The strip belongs to the section, including beneath the selected box. */
        CLAY(FOCAL_IDI("band", index), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->rail_width), CLAY_SIZING_GROW(0)}},
        }) {}
        if (rail_focused) strip(FOCAL_ID("strip"), strip_color(kind, theme), theme);
        if (retained) {
            FOCAL_LAYER_RETAIN(layer, .layout = box.layout, .floating = box.floating,
                               .backgroundColor = box.backgroundColor);
        } else FOCAL_LAYER(layer, .layout = box.layout, .floating = box.floating,
                            .backgroundColor = box.backgroundColor) {
#ifndef FM_XPP_NATIVE_FOCAL_MENU
            /* Stock's marks fill more of the tab than the icons do. */
            rail_glyph(artwork.stock_glyph_size, artwork.ink, artwork.behind, artwork.stock_glyph, 0);
            page_marks(&artwork, theme->tab_height);
            if (artwork.my_menu) {
                Clay_TextElementConfig label = digit;
                label.fontSize = artwork.icon_size;
                label.fontId = artwork.my_menu_font;
                my_menu_text(FOCAL_ID("my-menu-icon"), artwork.icon_size, CLAY_STRING("MY"), label);
                if (artwork.glyph) {
                    char *text = Focal_layoutText(5);
                    if (text) {
                        int length = x70_utf8_encode(text, artwork.glyph);
                        Clay_TextElementConfig profile = digit;
                        profile.fontSize = artwork.profile_size;
                        my_menu_text(FOCAL_ID("my-menu-profile"), artwork.digit.width,
                                     (Clay_String){.length = length, .chars = text}, profile);
                    }
                }
            }
#else
            if (artwork.glyph) {
                char *text = Focal_layoutText(5);
                if (text) {
                    int length = x70_utf8_encode(text, artwork.glyph);
                    CLAY_TEXT(((Clay_String){.length = length, .chars = text}), CLAY_TEXT_CONFIG({
                        .fontSize = artwork.icon_size, .textColor = artwork.ink,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
#endif
            if (artwork.id) {
                CLAY(FOCAL_IDI("icon", index), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(artwork.icon_size), CLAY_SIZING_FIXED(artwork.icon_size)}},
                    .backgroundColor = artwork.ink,
                    .image = {.imageData = (void *)(uintptr_t)artwork.id},
                }) {}
                if (artwork.number)
                    CLAY_TEXT(((Clay_String){.length = artwork.number < 10u ? 1 : 2,
                        .chars = tab_number_text[artwork.number]}), CLAY_TEXT_CONFIG({
                            .fontSize = artwork.digit_size, .textColor = artwork.ink,
                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
    }
}

#ifdef FM_XPP_NATIVE_FOCAL_MENU
/* A full-width row of the stock rail outside the tabs: the band's stretch and,
 * while the rail has focus, the neutral strip at its edge. */
static void rail_fill(Clay_ElementId id, Clay_SizingAxis height,
                      const struct Focal_Theme *theme, int rail_focused)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), height},
                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
    }) {
        CLAY(FOCAL_ID("stock-rail-fill"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->rail_width), CLAY_SIZING_GROW(0)}},
            .backgroundColor = rail_focused ? theme->rail_focused : theme->rail,
        }) {}
        if (rail_focused)
            strip(FOCAL_ID("stock-rail-fill-strip"), theme->tab_strip_remainder, theme);
    }
}

static int prefetch_glyph(unsigned int glyph, unsigned int size)
{
    char text[4];
    const Clay_TextElementConfig config = {.fontSize = (uint16_t)size,
        .wrapMode = CLAY_TEXT_WRAP_NONE};
    return !glyph || Focal_prefetchText((Clay_StringSlice){.chars = text,
        .length = (int32_t)x70_utf8_encode(text, glyph)}, &config);
}

/* Every entry's marks at both the selected and the unselected size, once per
 * set of marks: a mark first shown at a size is laid out with estimated
 * metrics, so the first move along the rail drew the newly selected mark (and
 * the one it left) off centre and clipped until its glyph arrived. The menu's
 * rows fill the queue as it opens: until every mark is queued, the next
 * layout asks again. */
static void rail_prefetch(const struct Focal_TabRailProps *props, unsigned int count,
                          const struct Focal_Theme *theme, uint32_t *prefetched)
{
    uint32_t key = 2166136261u;
    unsigned int index;
    for (index = 0; index < count; ++index)
        key = (key ^ ((uint32_t)props->rail_glyph[index] << 16 ^ props->rail_accessory_glyph[index] ^
                      (uint32_t)props->rail_accent[index] << 8)) * 16777619u;
    key ^= theme->tab_box_width << 20 ^ theme->rail_width << 10 ^ theme->tab_selected_scale_percent;
    if (!key) key = 1u;
    if (*prefetched == key) return;
    int queued = 1;
    for (index = 0; index < count; ++index) {
        const unsigned int kind = props->rail_accent[index] <= FOCAL_ACCENT_MY_MENU ?
            props->rail_accent[index] : FOCAL_ACCENT_RED;
        const unsigned int size = (kind == FOCAL_ACCENT_BLUE ? theme->tab_setup_size :
            kind == FOCAL_ACCENT_GREEN ? theme->tab_playback_size : theme->tab_camera_size) +
            theme->menu_rail_icon_grow;
        if (props->rail_accessory_glyph[index]) {
            queued &= prefetch_glyph(props->rail_glyph[index], theme->rail_width * 3u / 5u);
            queued &= prefetch_glyph(props->rail_glyph[index], theme->tab_box_width * 3u / 5u);
            queued &= prefetch_glyph(props->rail_accessory_glyph[index], theme->rail_width / 4u);
            queued &= prefetch_glyph(props->rail_accessory_glyph[index], theme->tab_box_width / 4u);
        } else {
            queued &= prefetch_glyph(props->rail_glyph[index], size);
            queued &= prefetch_glyph(props->rail_glyph[index],
                                     (size * theme->tab_selected_scale_percent + 50u) / 100u);
        }
    }
    if (queued) *prefetched = key;
}

/* A vector icon as large as the filled cell of a pictogram, in the ink. */
static void rail_icon(unsigned int size, Clay_Color ink, unsigned int icon)
{
    const unsigned int box = (size * 26u + 15u) / 30u;
    CLAY(FOCAL_ID("stock-rail-icon"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(box), CLAY_SIZING_FIXED(box)}},
        .backgroundColor = ink,
        .image = {.imageData = (void *)(uintptr_t)icon},
    }) {}
}

static void rail_mark(const struct Focal_TabRailProps *props, unsigned int index,
                      unsigned int size, Clay_Color ink, Clay_Color behind)
{
    if (props->rail_icon[index]) rail_icon(size, ink, props->rail_icon[index]);
    else rail_glyph(size, ink, behind, props->rail_glyph[index], 0);
}

/* A pictogram with an accessory glyph (MY + the active profile's glyph): the
 * pair sits as one group, without a gap of its own (the accessory's side
 * bearing separates them), centred in the entry. In the selected box with the
 * LEFT cue, the group is centred in the space to the right of the cue. */
static void rail_entry(const struct Focal_TabRailProps *props, unsigned int index,
                       unsigned int size, int selected, int cue, Clay_Color ink, Clay_Color behind)
{
    const unsigned int accessory = props->rail_accessory_glyph[index];
    if (!accessory) {
        rail_mark(props, index, size, ink, behind);
        return;
    }
    const struct Focal_Theme *theme = Focal_theme();
    const unsigned int width = selected ? theme->tab_box_width : theme->rail_width;
    const unsigned int cue_width = cue ? theme->focus_stripe_width + theme->key_action.text_size / 2u : 0u;
    CLAY(FOCAL_ID("rail-entry-art"), {
        .layout = {.sizing = {selected ? CLAY_SIZING_GROW(0) : CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                   .padding = {.left = (uint16_t)cue_width},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        rail_mark(props, index, width * 3u / 5u, ink, behind);
        rail_glyph(width / 4u, ink, behind, accessory, 1);
    }
}
#endif

void Focal_TabRail_pageBoxes(unsigned int width, unsigned int height,
                            unsigned int page, unsigned int pages, Clay_Color ink)
{
    if (pages < 2) return;
    const unsigned int size = height / 9u;
    unsigned int gap = 0;
    float side = size;
    if (pages * size > width) {
        side = (float)width / pages;
    } else {
        const unsigned int available_gap = (width - pages * size) / (pages - 1u);
        gap = available_gap < size / 2u ? available_gap : size / 2u;
    }
    CLAY(FOCAL_ID("tab-page-boxes"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                   .childGap = gap, .padding = {.top = size / 2u}},
    }) {
        Clay_ElementDeclaration marker = {
            .layout = {.sizing = {CLAY_SIZING_FIXED(side), CLAY_SIZING_FIXED(side)}},
            .border = {.color = ink, .width = CLAY_BORDER_ALL(1)},
        };
        for (unsigned int index = 0; index < pages; ++index) {
            marker.backgroundColor = index == page ? ink : (Clay_Color){0};
            Clay__OpenElementWithId(FOCAL_IDI("tab-page-box", index));
            Clay__ConfigureOpenElementPtr(&marker);
            Clay__CloseElement();
        }
    }
}

void Focal_TabRail(struct Focal_TabRailProps props)
{
    FOCAL_COMPONENT(TabRail) {
#ifdef FM_XPP_NATIVE_FOCAL_MENU
    if (props.rail_count) {
        /* The X-T20's stock rail, as the camera's own menu screen draws it
         * (xt20_menu_screen.c): a band over the gutter down the screen's
         * whole height, its tabs in a centered stack of fixed slots, and the
         * selected tab a flat box over the band. The glyph is the stock
         * title's pictogram: a filled cell with the artwork cut out (the
         * cell inks the glyph and the artwork shows the color behind it),
         * so no square badge appears around it. */
        const struct Focal_Theme *theme = Focal_theme();
        const unsigned int count = props.rail_count < FOCAL_TABS ? props.rail_count : FOCAL_TABS;
        const int rail_focused = props.focus_scope == FOCAL_FOCUS_SCOPE_TABS;
        const Clay_ElementId tabs = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("tabs");
        const Clay_ElementId rail = FOCAL_ID("stock-rail");
        const unsigned int slots = theme->menu_rail_slots ? theme->menu_rail_slots : count;
        const unsigned int slot = theme->menu_rail_slot_height ? theme->menu_rail_slot_height :
            (theme->tab_height * 8u + 3u) / 7u;
        const float spare = Focal_screenSize().height - (float)(slot * slots);
        const unsigned int top = spare > 0.0f ? (unsigned int)(spare / 2.0f) : 0u;
        const Clay_Color band = rail_focused ? theme->rail_focused : theme->rail;
        unsigned int active = count, index;
        for (index = 0; index < count; ++index)
            if (props.rail_entry[index] == props.tab) active = index;
        struct Focal_FocusGroup *group = 0;
        if (props.delegate) {
            struct tab_input *state = FOCAL_STATE(struct tab_input);
            if (!state) return;
            const uint32_t prefetched = state->prefetched;
            *state = (struct tab_input){props.delegate, props.context, tabs.id, count, prefetched};
            rail_prefetch(&props, count, theme, &state->prefetched);
            struct Focal_FocusGroupProps focus = {
                .preferred = count && active < count ?
                    Focal_TabRail_member(tabs.id, active) : 0,
                .wraps = 1, .dial = FOCAL_FOCUS_DIAL_ROWS,
                .on_focus = focused, .leave = leave, .on_select = selected,
                .context = state,
            };
            group = Focal_FocusGroup_open(tabs, &focus,
                (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
            if (group) group->remembered = focus.preferred;
        } else {
            Clay__OpenElementWithId(tabs);
            Clay__ConfigureOpenElement((Clay_ElementDeclaration){
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}});
        }
        FOCAL_LAYER(rail,
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->list_left), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->rail_gutter,
        ) {
            FOCAL_KEYED(slots + 2u)
                rail_fill(FOCAL_ID("stock-rail-top"), CLAY_SIZING_FIXED(top), theme,
                          rail_focused);
            for (index = 0; index < count; ++index) {
                const int entry_selected = (int)index == (int)active;
                const unsigned int kind = props.rail_accent[index] <= FOCAL_ACCENT_MY_MENU ? props.rail_accent[index] :
                    FOCAL_ACCENT_RED;
                const unsigned int overhang = theme->tab_box_overhang;
                unsigned int size = (kind == FOCAL_ACCENT_BLUE ? theme->tab_setup_size :
                    kind == FOCAL_ACCENT_GREEN ? theme->tab_playback_size : theme->tab_camera_size) +
                    theme->menu_rail_icon_grow;
                if (entry_selected)
                    size = (size * theme->tab_selected_scale_percent + 50u) / 100u;
                const Clay_Color ink = props.rail_dimmed[index] ? theme->text_disabled :
                    entry_selected ?
                    (rail_focused ? theme->tab_box_ink_focused : theme->tab_box_ink) :
                    (rail_focused ? theme->tab_ink_focused : theme->tab_ink);
                const Clay_Color selected = rail_focused ?
                    Focal_Theme_accent(theme, kind) : theme->tab_selected;
                FOCAL_KEYED(index) {
                    CLAY(((Clay_ElementId){.id = Focal_TabRail_member(tabs.id, index)}), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(slot)},
                                   .layoutDirection = CLAY_LEFT_TO_RIGHT},
                        .interactive = true,
                        .focusable = true,
                    }) {
                        /* The strip belongs to the section, including beneath
                         * the selected box. */
                        CLAY(FOCAL_ID("stock-rail-band"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->rail_width),
                                                  CLAY_SIZING_GROW(0)},
                                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                          .y = CLAY_ALIGN_Y_CENTER}},
                            .backgroundColor = band,
                        }) {
                            if (!entry_selected)
                                rail_entry(&props, index, size, 0, 0, ink, band);
                        }
                        if (rail_focused)
                            strip(FOCAL_ID("stock-rail-strip"),
                                  props.rail_neutral_separator ? theme->tab_strip_remainder :
                                  kind == FOCAL_ACCENT_MY_MENU ? theme->tab_strip_my_menu :
                                  kind == FOCAL_ACCENT_PURPLE ? theme->tab_strip_purple :
                                  strip_color(kind, theme), theme);
                        if (entry_selected)
                            CLAY(FOCAL_ID("stock-rail-box"), {
                                .layout = {.sizing = {CLAY_SIZING_FIXED(theme->tab_box_width),
                                                      CLAY_SIZING_FIXED(slot +
                                                          overhang * (index ? 2u : 1u))},
                                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                              .y = CLAY_ALIGN_Y_CENTER}},
                                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                             .offset = {.y = index ? -(float)overhang : 0.0f},
                                             .zIndex = 1},
                                .backgroundColor = selected,
                            }) {
                                rail_entry(&props, index, size, 1, rail_focused && props.rail_left_cue[index], ink, selected);
                                if (rail_focused && props.rail_left_cue[index]) {
                                    CLAY(FOCAL_ID("rail-left-cue"), {
                                        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
                                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 3,
                                            .offset = {theme->focus_stripe_width, 0},
                                            .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                                                .parent = CLAY_ATTACH_POINT_LEFT_CENTER}},
                                    }) {
                                        CLAY_TEXT(CLAY_STRING("<"), CLAY_TEXT_CONFIG({
                                            .fontSize = theme->key_action.text_size, .textColor = ink}));
                                    }
                                }
                                Focal_TabRail_pageBoxes(theme->tab_box_width, slot,
                                                        props.rail_page, props.rail_pages, ink);
                            }
                    }
                }
            }
            for (; index < slots; ++index) FOCAL_KEYED(index)
                rail_fill(FOCAL_ID("stock-rail-slot"), CLAY_SIZING_FIXED(slot), theme,
                          rail_focused);
            FOCAL_KEYED(slots + 3u)
                rail_fill(FOCAL_ID("stock-rail-remainder"), CLAY_SIZING_GROW(0), theme,
                          rail_focused);
        }
        if (props.delegate) Focal_FocusGroup_close();
        else Clay__CloseElement();
        return;
    }
#endif
        const struct Focal_Theme *theme = Focal_theme();
        const unsigned int count = props.tab_count < FOCAL_TABS ? props.tab_count : FOCAL_TABS;
        const int rail_focused = props.focus_scope == FOCAL_FOCUS_SCOPE_TABS;
        const Clay_ElementId tabs = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("tabs");
        const Clay_LayoutConfig layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}};
        if (props.delegate) {
            struct tab_input *state = FOCAL_STATE(struct tab_input);
            if (!state) return;
            *state = (struct tab_input){props.delegate, props.context, tabs.id, count};
            struct Focal_FocusGroupProps focus = {
                .preferred = count ? Focal_TabRail_member(tabs.id, props.tab) : 0,
                .wraps = 1, .on_focus = focused, .leave = leave, .on_select = selected,
                .context = state,
            };
            struct Focal_FocusGroup *group = Focal_FocusGroup_open(tabs, &focus, layout);
            if (group) group->remembered = focus.preferred;
        } else {
            Clay__OpenElementWithId(tabs);
            Clay__ConfigureOpenElement((Clay_ElementDeclaration){.layout = layout});
        }
        CLAY(FOCAL_ID("content"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->rail_gutter,
        }) {
            CLAY(FOCAL_ID("fill"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(theme->rail_width), CLAY_SIZING_GROW(0)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT},
                .backgroundColor = rail_focused ? theme->rail_focused : theme->rail,
            }) {}
            for (unsigned int i = 0; i < count; ++i) FOCAL_KEYED(i) tab(&props, i, tabs.id);
            CLAY(FOCAL_ID("remainder"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                    .layoutDirection = CLAY_LEFT_TO_RIGHT},
            }) {
                CLAY(FOCAL_ID("remainder-fill"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(theme->rail_width), CLAY_SIZING_GROW(0)}},
                }) {}
                if (rail_focused)
                    strip(FOCAL_ID("remainder-strip"), theme->tab_strip_remainder, theme);
            }
        }
        if (props.delegate) Focal_FocusGroup_close();
        else Clay__CloseElement();
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Shooting and setup tabs",
              .description = "The selected shooting tab has focus while the setup and playback tabs remain available.", .height = 390) {
    (void)props;
    SDK_PREVIEW_CONTAINER(CLAY_LEFT_TO_RIGHT, .childGap = 12, .padding = {0, 30, 18, 18}) {
        CLAY(FOCAL_ID("rail frame"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(Focal_theme()->list_left), CLAY_SIZING_GROW(0)}},
        }) {
            FOCAL_TAB_RAIL(.tabs = {FOCAL_ASSET_TAB_CAMERA_1, FOCAL_ASSET_TAB_CAMERA_2,
                                   FOCAL_ASSET_TAB_SETUP_1, FOCAL_ASSET_TAB_PLAYBACK_1},
                           .tab_count = 4, .tab = 1, .focus_scope = FOCAL_FOCUS_SCOPE_TABS);
        }
        FOCAL_GROUP("settings") {
            FOCAL_GROUP_ROW("quality", .label = "IMAGE QUALITY", .value = "FINE");
            FOCAL_GROUP_ROW("size", .label = "IMAGE SIZE", .value = "L 3:2");
        }
    }
}
#endif

static const unsigned int *(*rail_icons)(void);

void Focalized_setRailIcons(const unsigned int *(*icons)(void))
{
    rail_icons = icons;
}

const unsigned int *Focalized_railIcons(void)
{
    return rail_icons ? rail_icons() : 0;
}
