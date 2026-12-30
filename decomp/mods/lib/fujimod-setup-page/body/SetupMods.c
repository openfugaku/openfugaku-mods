/* MODS: the build's mods, those its firmware cannot run apart and dimmed.
 * The list only shows, so the view draws the page whole: UP, DOWN and the
 * dial scroll it a row at a time. LEFT and the back button return to Setup. */
#include "setup_page_parts.h"

#include "BackButton.h"
#include "FullPageTitle.h"
#include "focal_scroll_view.h"

struct SetupMods_State {
    uint32_t scroll;
    /* Events arrive outside a pass, where there is no theme to read. */
    float row_height;
};

/* A layer's drawing reaches 4095 px from its top, less than a full build's
 * mods, and a pass lays out a bounded number of elements (100 on some
 * bodies), fewer than a full build's rows. So the rows are drawn in blocks,
 * each a layer laid out in a pass of its own. */
enum { SETUP_MODS_BLOCK_ROWS = 16 };

/* A block: from the mod at `first`, the next SETUP_MODS_BLOCK_ROWS at most
 * that this firmware can run, or cannot. */
struct SetupMods_Block {
    uint16_t first, available;
};

static void SetupMods_row(const struct FM_SetupMod *mod)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_GroupStyle *style = &theme->group;
    CLAY(FOCAL_ID("mod"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->row_height)},
                   .padding = {.left = style->padding_left},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .border = {.color = style->hairline, .width = {.top = 1}},
    }) {
        FM_SetupPage_text(mod->name, style->label_size,
                          mod->available ? theme->text : theme->text_disabled);
    }
}

static void SetupMods_block(struct SetupMods_Block block)
{
    const struct FM_SetupState *s = FM_Setup_state();
    unsigned int rows = 0;
    CLAY(FOCAL_ID("rows"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .backgroundColor = Focal_theme()->group.group,
    }) {
        for (unsigned int i = block.first; i < s->mod_count && rows < SETUP_MODS_BLOCK_ROWS; ++i) {
            if (!s->mods[i].available != !block.available) continue;
            FOCAL_KEYED(i) SetupMods_row(&s->mods[i]);
            ++rows;
        }
    }
}
FOCAL_MEMOIZABLE(SetupMods_block, struct SetupMods_Block)

static void SetupMods_rows(const struct FM_SetupState *s, int available)
{
    const struct Focal_GroupStyle *style = &Focal_theme()->group;
    unsigned int i = 0;
    while (i < s->mod_count) {
        struct SetupMods_Block block = {(uint16_t)i, (uint16_t)(available != 0)};
        unsigned int rows = 0;
        if (!s->mods[i].available != !available) { ++i; continue; }
        for (; i < s->mod_count && rows < SETUP_MODS_BLOCK_ROWS; ++i)
            rows += !s->mods[i].available == !available;
        /* The block's box cannot depend on its content, which this pass does not lay out. */
        FOCAL_KEYED(block.first)
            FOCAL_LAYER_MEMO(FOCAL_ID("block"), SetupMods_block, &block,
                .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                      CLAY_SIZING_FIXED((float)rows * (float)style->row_height)}});
    }
    CLAY(FOCAL_ID("gap"), {.layout = {.sizing = {CLAY_SIZING_GROW(0),
        CLAY_SIZING_FIXED(style->group_gap)}}}) {}
}

static void SetupMods_list(const struct FM_SetupState *s)
{
    if (!s->mods) return;
    if (s->mods_available) FOCAL_GROUP("available", .fragment = 1) { SetupMods_rows(s, 1); }
    if (s->mods_available < s->mod_count) {
        struct FM_SetupPage_Line title = {0};
        FM_SetupPage_put(&title, "Not available on ");
        FM_SetupPage_put(&title, s->body);
        FM_SetupPage_put(&title, " ");
        FM_SetupPage_put(&title, s->firmware);
        FOCAL_SECTION("unavailable", .title = FM_SetupPage_copy(title.text).chars);
        FOCAL_GROUP("unavailable", .fragment = 1) { SetupMods_rows(s, 0); }
    }
}

static void SetupMods_scroll(const struct SetupMods_State *state, int rows)
{
    (void)Focal_ScrollView_scrollByID(state->scroll, (float)rows * state->row_height,
                                      (uint32_t)Focal_nowMs());
}

static int SetupMods_respond(void *context, uint16_t layer, const struct Focal_Event *event)
{
    const struct SetupMods_State *state = context;
    (void)layer;
    if (event->kind == FOCAL_MOVE && event->direction == FOCAL_UP) SetupMods_scroll(state, -1);
    else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_DOWN)
        SetupMods_scroll(state, 1);
    else if (event->kind == FOCAL_MOVE && event->direction == FOCAL_LEFT)
        FM_Menu_back();
    else if (event->kind == FOCAL_ADJUST && event->amount)
        SetupMods_scroll(state, event->amount > 0 ? 1 : -1);
    else return 0;
    return 1;
}

static void SetupMods_backTapped(void *context)
{
    (void)context;
    FM_Menu_back();
}

static void SetupMods(const struct FM_MenuView *view)
{
    FOCAL_COMPONENT(SetupMods) {
        struct SetupMods_State *state = FOCAL_STATE(struct SetupMods_State);
        if (!state) return;
        const struct Focal_Theme *theme = Focal_theme();
        const struct Focal_ScrollViewStyle scroll_style = {
            .indicator_width = theme->scrollbar_width,
            .indicator_inset = theme->scrollbar_inset,
            .indicator_min_length = theme->scrollbar_min_length,
            .indicator_color = theme->scrollbar_color,
        };
        const Clay_ElementId screen = FOCAL_ID("screen");
        const Clay_ElementId scroll = FOCAL_ID("scroll");
        struct Focal_Row title = {0};
        Focal_textSet(&title.label, view->node->label.utf8);
        state->scroll = scroll.id;
        state->row_height = theme->group.row_height;
        FOCAL_LAYER(screen,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = theme->group.page) {
            CLAY(FOCAL_ID("title"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0),
                                      CLAY_SIZING_FIXED(theme->title_height)},
                           .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = theme->group.page,
            }) {
                FOCAL_FULL_PAGE_TITLE(.title = &title,
                                      .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
            }
            FOCAL_BACK_BUTTON(.on_back = SetupMods_backTapped);
            FOCAL_SCROLL_VIEW(scroll, &scroll_style,
                              .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                              .padding = {0, 0, 12, 28}) {
                SetupMods_list(FM_Setup_state());
            }
        }
        Focal_own(screen.id, SetupMods_respond, 0, 0, state);
        Focal_focus(screen.id, screen.id);
    }
}
FM_MENU_VIEW(SetupMods);
