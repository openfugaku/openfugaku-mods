#include "FlyOutPicker.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_presentation.h"
#include "focal_scroll_view.h"
#include "x70_icons.h"
#include <string.h>

enum { SCREEN_WIDTH = 720, SCREEN_HEIGHT = 480, MARGIN = 8 };
/* A grid column is 60 wide; its cells are square with 4 between them. */
enum { GRID_COLUMN = 60, GRID_GAP = 4, TITLE_HEIGHT = 37, MIN_WIDTH = 220 };
/* The chevron lane of a list item that leads further. */
enum { MORE_WIDTH = FOCAL_FLY_OUT_MORE };

enum { NO_ITEM = UINT32_MAX };

/* The items are a focus group's members (focal_focus.h): the focus engine
 * moves focus between them, and the picker draws the focused one. */
struct fly_out_picker {
    struct Focal_FlyOutPickerProps props;
    uint32_t group_id, scroll_id;
    uint8_t was_presented, centered;
};

static float gap(const struct fly_out_picker *picker) { return picker->props.columns > 1 ? GRID_GAP : 0; }

static float row_height(const struct fly_out_picker *picker)
{
    const unsigned int columns = picker->props.columns;
    return columns > 1 ? (float)(GRID_COLUMN * columns - GRID_GAP * (columns - 1)) / columns :
        FOCAL_FLY_OUT_ROW;
}

static float content_width(const struct fly_out_picker *picker)
{
    const unsigned int columns = picker->props.columns;
    if (columns > 1) return GRID_COLUMN * columns + 2;
    return picker->props.width + 2 > MIN_WIDTH ? picker->props.width + 2 : MIN_WIDTH;
}

static float content_height(const struct fly_out_picker *picker)
{
    const unsigned int columns = picker->props.columns;
    const unsigned int rows = (picker->props.count + columns - 1u) / columns;
    const float title = picker->props.title ? TITLE_HEIGHT : 0;
    return title + 2 + (rows ? rows * row_height(picker) + (rows - 1u) * gap(picker) : 0);
}

/* A presentation opens with its initial item's row centered; the focus
 * engine keeps the focused item in view from then on. */
static int place(void *context, uint16_t layer, double now)
{
    struct fly_out_picker *picker = context;
    struct Focal_ScrollMetrics metrics;
    (void)layer;
    if (!picker->props.count || picker->centered ||
        !Focal_ScrollView_metrics(picker->scroll_id, &metrics)) return 0;
    const unsigned int initial = picker->props.initial < picker->props.count ?
        picker->props.initial : picker->props.count - 1u;
    const float height = row_height(picker);
    const float top = (initial / picker->props.columns) * (height + gap(picker));
    (void)Focal_ScrollView_scrollToID(picker->scroll_id,
        top - (metrics.viewport.height - height) / 2, 1, (uint32_t)now);
    picker->centered = 1;
    return 0;
}

static int leads_further(const struct fly_out_picker *picker, unsigned int index)
{
    const struct Focal_FlyOutPickerDelegate *delegate = picker->props.delegate;
    return picker->props.columns <= 1 && delegate->has_more && delegate->more &&
        index < picker->props.count && delegate->has_more(picker->props.context, index);
}

static uint32_t cell_id(const struct fly_out_picker *picker, unsigned int index)
{
    return Focal_childID(picker->group_id, index + 1u);
}

static uint32_t more_id(const struct fly_out_picker *picker, unsigned int index)
{
    return Focal_childID(picker->group_id, 0x10000u + index);
}

static unsigned int index_of(const struct fly_out_picker *picker, uint32_t member)
{
    for (unsigned int i = 0; i < picker->props.count; ++i)
        if (cell_id(picker, i) == member) return i;
    return NO_ITEM;
}

static void focused(void *context, uint32_t member)
{
    (void)member;
    Focal_relayout(context);
}

static void selected(void *context, uint32_t member)
{
    const struct fly_out_picker *picker = context;
    const unsigned int index = index_of(picker, member);
    if (picker->props.presented && index != NO_ITEM && picker->props.delegate->chosen)
        picker->props.delegate->chosen(picker->props.context, index);
}

static void dismiss(void *context)
{
    const struct fly_out_picker *picker = context;
    if (picker->props.delegate->dismiss) picker->props.delegate->dismiss(picker->props.context);
}

/* The picker is modal: BACK dismisses it, RIGHT on an item that leads
 * further follows it, and app keys stop here. */
static int on_event(void *context, uint32_t member, const struct Focal_Event *event)
{
    struct fly_out_picker *picker = context;
    const unsigned int index = index_of(picker, member);
    switch (event->kind) {
    case FOCAL_BACK:
        dismiss(picker);
        return 1;
    case FOCAL_KEY:
        return 1;
    case FOCAL_MOVE:
        if (event->direction == FOCAL_RIGHT && picker->props.presented &&
            index != NO_ITEM && leads_further(picker, index)) {
            picker->props.delegate->more(picker->props.context, index);
            return 1;
        }
        return 0;
    default:
        return 0;
    }
}

static int hold_edge(void *context, uint8_t direction)
{
    (void)context;
    (void)direction;
    return 1;
}

/* A tap on an item's chevron follows it further. */
static int more_tap(void *context, const struct Focal_Gesture *gesture)
{
    const struct fly_out_picker *picker = context;
    for (unsigned int i = 0; i < picker->props.count; ++i) {
        if (more_id(picker, i) != gesture->attached) continue;
        if (!leads_further(picker, i)) return 0;
        if (gesture->phase == FOCAL_GESTURE_RECOGNIZED)
            picker->props.delegate->more(picker->props.context, i);
        return 1;
    }
    return 0;
}

static void dismissed(void *context)
{
    const struct fly_out_picker *picker = context;
    if (picker->props.delegate->dismissed) picker->props.delegate->dismissed(picker->props.context);
}

static void active_dot(void)
{
    CLAY(FOCAL_ID("selected-dot"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(8), CLAY_SIZING_FIXED(8)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {-3, 3}, .attachPoints = {
            .element = CLAY_ATTACH_POINT_RIGHT_TOP, .parent = CLAY_ATTACH_POINT_RIGHT_TOP}},
        .backgroundColor = Focal_Material_surface(Focal_theme()->material, FOCAL_SURFACE_ACCENT).fill,
        .cornerRadius = CLAY_CORNER_RADIUS(4),
    }) {}
}

static void cell(const struct fly_out_picker *picker, unsigned int index, int focused)
{
    const struct Focal_Theme *theme = Focal_theme();
    const int current = picker->props.current == (int)index;
    const int grid = picker->props.columns > 1;
    const struct Focal_Material cursor = Focal_Material_surface(theme->material, FOCAL_SURFACE_POPUP_CURSOR);
    if (grid) {
        CLAY(((Clay_ElementId){.id = cell_id(picker, index)}), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = focused ? cursor.fill : (Clay_Color){0},
            .border = focused ? cursor.edge : (Clay_BorderElementConfig){{0}},
            .cornerRadius = Focal_Material_corners(theme->material, 10),
            .interactive = true, .focusable = true,
        }) {
            picker->props.delegate->draw(picker->props.context, index, focused, current);
            if (current) active_dot();
        }
        return;
    }
    Clay_BorderElementConfig edge = cursor.edge;
    if (!focused) {
        edge = (Clay_BorderElementConfig){{0}};
        if (index) edge = (Clay_BorderElementConfig){
            .color = Focal_Material_surface(theme->material, FOCAL_SURFACE_POPUP_SEPARATOR).fill,
            .width = {.top = 1}};
    }
    CLAY(((Clay_ElementId){.id = cell_id(picker, index)}), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .padding = {.left = 12, .right = 16}, .childGap = 10,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = focused ? cursor.fill : (Clay_Color){0},
        .border = edge,
        .interactive = true, .focusable = true,
    }) {
        CLAY(FOCAL_ID("check"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_FLY_OUT_CHECK - 10), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            if (current) CLAY(FOCAL_ID("selected-check"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(20), CLAY_SIZING_FIXED(20)}},
                .backgroundColor = Focal_Material_surface(theme->material, FOCAL_SURFACE_POPUP_CHECK).fill,
                .image = {.imageData = (void *)(uintptr_t)X70_ICON_CHECK},
            }) {}
        }
        CLAY(FOCAL_ID("label"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .clip = {.horizontal = true, .compressChildren = true},
        }) { picker->props.delegate->draw(picker->props.context, index, focused, current); }
        if (leads_further(picker, index)) {
            (void)Focal_Gesture_attach(more_id(picker, index), FOCAL_GESTURE_TAP, 0,
                                       more_tap, (void *)picker);
            CLAY(((Clay_ElementId){.id = more_id(picker, index)}), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(MORE_WIDTH), CLAY_SIZING_GROW(0)},
                           .childAlignment = {.x = CLAY_ALIGN_X_RIGHT, .y = CLAY_ALIGN_Y_CENTER}},
                .interactive = true,
            }) {
                CLAY(FOCAL_ID("chevron"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(14), CLAY_SIZING_FIXED(22)}},
                    .backgroundColor = theme->text,
                    .image = {.imageData = (void *)(uintptr_t)X70_ICON_CHEVRON_RIGHT},
                }) {}
            }
        }
    }
}

struct fly_out_rows {
    const struct fly_out_picker *picker;
    unsigned int count, focused, columns;
    int current;
};

static void picker_rows(struct fly_out_rows props)
{
    const struct fly_out_picker *picker = props.picker;
    const unsigned int columns = props.columns;
    const unsigned int count = (props.count + columns - 1u) / columns;
    const float height = row_height(picker);
    CLAY(FOCAL_ID("rows"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = gap(picker)},
    }) {
        for (unsigned int r = 0; r < count; ++r) FOCAL_KEYED(r) {
            CLAY(FOCAL_ID("row"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)},
                           .childGap = gap(picker)},
            }) {
                for (unsigned int c = 0; c < columns; ++c) FOCAL_KEYED(c) {
                    const unsigned int index = r * columns + c;
                    if (index < picker->props.count) cell(picker, index, index == props.focused);
                    else CLAY(FOCAL_ID("empty"), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                    }) {}
                }
            }
        }
    }
}
FOCAL_MEMOIZABLE(picker_rows, struct fly_out_rows)

static float rows_height(const struct fly_out_picker *picker)
{
    const unsigned int columns = picker->props.columns;
    const unsigned int count = (picker->props.count + columns - 1u) / columns;
    return count ? count * row_height(picker) + (count - 1u) * gap(picker) : 0;
}

static void rows(struct fly_out_picker *picker)
{
    const unsigned int columns = picker->props.columns;
    const float height = rows_height(picker);
    const Clay_ElementId content = FOCAL_ID("options");
    unsigned int focused = NO_ITEM;
    for (unsigned int i = 0; i < picker->props.count; ++i)
        if (Focal_focused(cell_id(picker, i))) focused = i;
    const struct fly_out_rows props = {.picker = picker, .count = picker->props.count,
        .focused = focused, .columns = columns, .current = picker->props.current};
    FOCAL_LAYER_MEMO(content, picker_rows, &props,
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)}});
    Focal_own(content.id, 0, 0, place, picker);
}

void Focal_FlyOutPicker(struct Focal_FlyOutPickerProps props)
{
    if (!props.delegate || !props.delegate->draw) return;
    FOCAL_COMPONENT(FlyOutPicker) {
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("picker");
        struct fly_out_picker *picker = FOCAL_STATE(struct fly_out_picker);
        const struct Focal_Theme *theme = Focal_theme();
        if (!picker || !theme) return;
        const Clay_ElementId group_id = FOCAL_ID("group"), scroll = FOCAL_ID("scroll");
        const int opening = props.presented && !picker->was_presented;
        picker->was_presented = props.presented;
        picker->props = props;
        if (!picker->props.columns) picker->props.columns = 1;
        picker->group_id = group_id.id;
        picker->scroll_id = scroll.id;
        if (opening) picker->centered = 0;
        const unsigned int initial = props.initial < props.count ? props.initial :
            props.count ? props.count - 1u : 0;
        const uint32_t entry = props.count ? cell_id(picker, initial) : 0;
        /* A grid's rows flow into each other; the dial steps through the
         * items in order. Neither wraps. */
        const struct Focal_FocusGroupProps group = {
            .preferred = entry, .flows = picker->props.columns > 1,
            .dial = FOCAL_FOCUS_DIAL_ORDER, .on_focus = focused, .on_select = selected,
            .on_event = on_event, .leave = hold_edge, .context = picker,
        };
        const float width = content_width(picker);
        float height = content_height(picker);
        if (height > SCREEN_HEIGHT - 2 * MARGIN) height = SCREEN_HEIGHT - 2 * MARGIN;
        const struct Focal_PopupPanel popup = Focal__popupPanel((struct Focal_PopupPanelRequest){
            .theme = theme, .anchor = props.anchor, .left = props.left,
            .width = width, .height = height, .presented = props.presented,
            .focus_id = group_id.id,
            .on_dismiss = dismiss, .on_dismissed = dismissed, .context = picker});
        if (Focal_Presentation_open(id, &popup.style, &popup.presentation)) {
            /* Each presentation opens at its initial item. */
            if (opening && entry) Focal_focus(group_id.id, entry);
            CLAY(FOCAL_ID("sheet"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM, .padding = CLAY_PADDING_ALL(1)},
                FOCAL_MATERIAL_FILL(popup.material), .border = popup.material.edge,
                .cornerRadius = popup.corners, .clip = {.horizontal = true, .vertical = true},
            }) {
                if (props.title) CLAY(FOCAL_ID("title"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(TITLE_HEIGHT)},
                               .padding = {.left = 12, .top = 8}},
                }) {
                    const Clay_String title = Focal_text(props.title, strlen(props.title));
                    CLAY_TEXT(title, CLAY_TEXT_CONFIG({.fontSize = 21, .fontId = 1,
                        .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
                static const struct Focal_ScrollViewStyle scroll_style = {.focus_margin = 4};
                FOCAL_SCROLL_VIEW(scroll, &scroll_style,
                    .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                    /* The items' group is the scroll view's content, so the
                     * focus engine reveals the item that takes focus. */
                    FOCAL_FOCUS_GROUP(group_id, &group, .sizing = {CLAY_SIZING_GROW(0),
                                      CLAY_SIZING_FIXED(rows_height(picker))}) {
                        rows(picker);
                    }
                    Focal_ScrollView_observe(Focal_ScrollView_current(), group_id.id);
                }
            }
            Focal_Presentation_close();
        }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

static const char *const preview_choices[] = {"Auto", "Daylight", "Shade"};

static void preview_draw(void *context, unsigned int index, int focused, int current)
{
    (void)context;
    (void)focused;
    (void)current;
    const char *label = preview_choices[index];
    CLAY_TEXT(Focal_text(label, strlen(label)), CLAY_TEXT_CONFIG({
        .fontSize = 28, .textColor = Focal_theme()->text,
        .wrapMode = CLAY_TEXT_WRAP_NONE,
    }));
}

static void preview_choose(void *context, unsigned int index)
{
    *(unsigned int *)context = index;
    Focal_relayout(context);
}

FOCAL_PREVIEW("White balance fly-out", .height = 260,
              .description = "Tap a white balance option to move the checkmark.") {
    static const struct Focal_FlyOutPickerDelegate delegate = {
        .draw = preview_draw, .chosen = preview_choose,
    };
    (void)props;
    FOCAL_COMPONENT(FlyOutPickerPreview) {
        unsigned int *selected = FOCAL_STATE(unsigned int);
        if (!selected) return;
        SDK_PREVIEW_PAGE(.padding = {28, 28, 40, 12}) {
            const Clay_ElementId anchor = FOCAL_ID("white balance row");
            CLAY(anchor, {
                .layout = {.sizing = {CLAY_SIZING_FIXED(260), CLAY_SIZING_FIXED(57)},
                           .padding = {.left = 14}, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .backgroundColor = {54, 55, 60, 255}, .cornerRadius = CLAY_CORNER_RADIUS(10),
            }) {
                SDK_PREVIEW_LABEL("WHITE BALANCE");
            }
            FOCAL_FLY_OUT_PICKER(.count = sizeof preview_choices / sizeof *preview_choices,
                                .initial = *selected, .current = *selected,
                                .anchor = anchor.id, .left = 270, .width = 320, .presented = 1,
                                .delegate = &delegate, .context = selected);
        }
    }
}
#endif
