#include "SectionFrame.h"
#include "components_internal.h"
#include "focal_focus.h"
#include "focal_gesture.h"
#include "focal_scroll_view.h"

enum { RAIL_WIDTH = 60, COLUMN_WIDTH = 392, COLUMN_INSET = 6 };
enum { RAIL_TOP = 8, RAIL_GAP = 4, RAIL_PLATE = 52, RAIL_ICON = 32, RAIL_DOT = 9, RAIL_RING = 2 };
enum { SECTION_LOOKAHEAD = 60, BOTTOM_THRESHOLD = 4 };

struct section_frame {
    struct Focal_SectionFrameProps props;
    uint32_t control_id, rail_id, stops_id, scroll_id;
    uint32_t visible;
    /* Scroll to the focused section at the next placement; or keep the
     * scroll for the rail focus about to arrive (BACK from a stop). */
    uint8_t scroll_section, keep_scroll;
};

static unsigned int section_height(const struct Focal_SectionFrameSection *section)
{
    unsigned int height = section->top + section->bottom;
    for (unsigned int i = 0; i < section->count; ++i)
        height += section->rows[i].height + (i ? section->gap : 0);
    return height;
}

static int find_section(const struct section_frame *frame, uint32_t id)
{
    for (unsigned int i = 0; i < frame->props.count; ++i)
        if (frame->props.sections[i].id == id) return (int)i;
    return -1;
}

static float section_top(const struct section_frame *frame, int index)
{
    float top = 0;
    for (int i = 0; i < index; ++i) top += section_height(&frame->props.sections[i]);
    return top;
}

static uint32_t stop(const struct Focal_SectionFrameRow *row, unsigned int column)
{
    if (column >= FOCAL_SECTION_ROW_CELLS || row->decorative & (1u << column)) return 0;
    return row->cells[column];
}

static unsigned int cell_count(const struct Focal_SectionFrameRow *row)
{
    unsigned int count = 0;
    while (count < FOCAL_SECTION_ROW_CELLS && row->cells[count]) ++count;
    return count;
}

/* The rail and the column of stops are focus groups inside the frame's. */
static uint32_t rail_group(uint32_t control)
{
    return Focal_idIndexed(control, CLAY_STRING("rail"), 0).id;
}

static uint32_t stops_group(uint32_t control)
{
    return Focal_idIndexed(control, CLAY_STRING("stops"), 0).id;
}

static uint32_t rail_element(uint32_t control, uint32_t section)
{
    return Focal_childID(rail_group(control), section);
}

static uint32_t stop_element(uint32_t control, uint32_t cell)
{
    return Focal_childID(control, cell);
}

void Focal_SectionFrame_focus(uint32_t frame, uint32_t cell)
{
    Focal_focus(stops_group(frame), stop_element(frame, cell));
}

/* The cell whose element is `element`, whether it is decorative, and its
 * section; 0 for none. */
static uint32_t cell_of(const struct section_frame *frame, uint32_t element,
                        int *decorative, int *section)
{
    for (unsigned int s = 0; s < frame->props.count; ++s) {
        const struct Focal_SectionFrameSection *sec = &frame->props.sections[s];
        for (unsigned int r = 0; r < sec->count; ++r) {
            const struct Focal_SectionFrameRow *row = &sec->rows[r];
            for (unsigned int c = 0; c < FOCAL_SECTION_ROW_CELLS && row->cells[c]; ++c) {
                if (stop_element(frame->control_id, row->cells[c]) != element) continue;
                if (decorative) *decorative = !stop(row, c);
                if (section) *section = (int)s;
                return row->cells[c];
            }
        }
    }
    return 0;
}

static int has_stop(const struct section_frame *frame, uint32_t cell)
{
    int decorative = 1;
    return cell && cell_of(frame, stop_element(frame->control_id, cell), &decorative, 0) &&
        !decorative;
}

static int plate_section(const struct section_frame *frame, uint32_t element)
{
    for (unsigned int i = 0; i < frame->props.count; ++i)
        if (rail_element(frame->control_id, frame->props.sections[i].id) == element) return (int)i;
    return -1;
}

static int on_rail(const struct section_frame *frame)
{
    return Focal_focusedLayer() == frame->rail_id;
}

/* The section holding focus, on the rail or in the column; -1 for none. */
static int focused_section(const struct section_frame *frame)
{
    for (unsigned int s = 0; s < frame->props.count; ++s) {
        const struct Focal_SectionFrameSection *section = &frame->props.sections[s];
        if (Focal_focused(rail_element(frame->control_id, section->id))) return (int)s;
        for (unsigned int r = 0; r < section->count; ++r)
            for (unsigned int c = 0; c < FOCAL_SECTION_ROW_CELLS; ++c) {
                const uint32_t id = stop(&section->rows[r], c);
                if (id && Focal_focused(stop_element(frame->control_id, id))) return (int)s;
            }
    }
    return -1;
}

static void focus_stop(struct section_frame *frame, uint32_t cell)
{
    if (has_stop(frame, cell)) Focal_focus(frame->stops_id, stop_element(frame->control_id, cell));
}

static int offer(struct section_frame *frame, uint32_t cell, const struct Focal_Event *event)
{
    const struct Focal_SectionFrameDelegate *delegate = frame->props.delegate;
    uint32_t next = 0;
    if (!delegate->input || !delegate->input(frame->props.context, cell, event, &next)) return 0;
    if (next) focus_stop(frame, next);
    return 1;
}

/* ---- The rail ---------------------------------------------------------- */

static void enter_section(struct section_frame *frame, int index)
{
    if (index >= 0) focus_stop(frame, frame->props.sections[index].entry);
}

static int rail_event(void *context, uint32_t member, const struct Focal_Event *event)
{
    struct section_frame *frame = context;
    switch (event->kind) {
    case FOCAL_ACTIVATE:
        enter_section(frame, plate_section(frame, member));
        return 1;
    case FOCAL_BACK:
        if (frame->props.delegate->leave) frame->props.delegate->leave(frame->props.context);
        return 1;
    case FOCAL_KEY:
        return offer(frame, 0, event);
    default:
        return 0;
    }
}

/* RIGHT from the rail enters the section; the rail's other edges hold. */
static int rail_leave(void *context, uint8_t direction)
{
    struct section_frame *frame = context;
    if (direction == FOCAL_RIGHT) enter_section(frame, focused_section(frame));
    return 1;
}

static void rail_focus(void *context, uint32_t member)
{
    struct section_frame *frame = context;
    if (!member) return;
    if (frame->keep_scroll) frame->keep_scroll = 0;
    else frame->scroll_section = 1;
    if (frame->props.delegate->focus_changed)
        frame->props.delegate->focus_changed(frame->props.context, 0);
    Focal_relayout(frame);
}

/* ---- The column -------------------------------------------------------- */

static int stops_event(void *context, uint32_t member, const struct Focal_Event *event)
{
    struct section_frame *frame = context;
    int section = -1;
    const uint32_t cell = cell_of(frame, member, 0, &section);
    if (!cell) return 0;
    if (offer(frame, cell, event)) return 1;
    switch (event->kind) {
    case FOCAL_MOVE:
    case FOCAL_KEY:
        return 0;
    case FOCAL_BACK:
        frame->keep_scroll = 1;
        Focal_focus(frame->rail_id,
                    rail_element(frame->control_id, frame->props.sections[section].id));
        return 1;
    default:
        return 1;
    }
}

static void stops_select(void *context, uint32_t member)
{
    struct section_frame *frame = context;
    const uint32_t cell = cell_of(frame, member, 0, 0);
    if (cell) (void)offer(frame, cell, &(struct Focal_Event){.kind = FOCAL_ACTIVATE});
}

static int hold_edge(void *context, uint8_t direction)
{
    (void)context;
    (void)direction;
    return 1;
}

static void stops_focus(void *context, uint32_t member)
{
    struct section_frame *frame = context;
    const uint32_t cell = cell_of(frame, member, 0, 0);
    if (!cell) return;
    if (frame->props.delegate->focus_changed)
        frame->props.delegate->focus_changed(frame->props.context, cell);
    Focal_relayout(frame);
}

/* ---- Touches ----------------------------------------------------------- */

static int cell_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct section_frame *frame = context;
    const struct Focal_SectionFrameDelegate *delegate = frame->props.delegate;
    int decorative = 0;
    const uint32_t cell = cell_of(frame, gesture->attached, &decorative, 0);
    if (!cell) return 0;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    if (delegate->gesture(frame->props.context, cell, gesture)) return 1;
    if (decorative) return delegate->gesture(frame->props.context, 0, gesture);
    (void)offer(frame, cell, &(struct Focal_Event){.kind = FOCAL_ACTIVATE});
    return 1;
}

static int cell_pan(void *context, const struct Focal_Gesture *gesture)
{
    struct section_frame *frame = context;
    const uint32_t cell = cell_of(frame, gesture->attached, 0, 0);
    return cell && frame->props.delegate->gesture(frame->props.context, cell, gesture);
}

static int cell_hold(void *context, const struct Focal_Gesture *gesture)
{
    struct section_frame *frame = context;
    int decorative = 1;
    const uint32_t cell = cell_of(frame, gesture->attached, &decorative, 0);
    return cell && !decorative &&
        frame->props.delegate->hold(frame->props.context, cell, gesture);
}

/* A tap between the cells. */
static int gap_tap(void *context, const struct Focal_Gesture *gesture)
{
    struct section_frame *frame = context;
    if (gesture->phase != FOCAL_GESTURE_RECOGNIZED) return 1;
    return frame->props.delegate->gesture(frame->props.context, 0, gesture);
}

static int place(void *context, uint16_t layer, double now)
{
    struct section_frame *frame = context;
    struct Focal_ScrollMetrics view;
    Focal_setLayerOpacity(layer, frame->props.covered ? 0.0f : 1.0f);
    if (!Focal_ScrollView_metrics(frame->scroll_id, &view)) return 0;
    if (frame->scroll_section) {
        const int index = focused_section(frame);
        frame->scroll_section = 0;
        if (index >= 0) (void)Focal_ScrollView_scrollToID(frame->scroll_id,
            section_top(frame, index) - COLUMN_INSET, 0, (uint32_t)now);
    }

    float top = 0;
    uint32_t visible = frame->props.sections[0].id;
    for (unsigned int i = 0; i < frame->props.count; ++i) {
        const struct Focal_SectionFrameSection *section = &frame->props.sections[i];
        if (top <= view.offset + SECTION_LOOKAHEAD) visible = section->id;
        top += section_height(section);
    }
    top += frame->props.trailing_space;
    if (top > view.viewport.height && view.offset + view.viewport.height >= top - BOTTOM_THRESHOLD)
        visible = frame->props.sections[frame->props.count - 1u].id;
    if (frame->visible != visible) {
        frame->visible = visible;
        if (!on_rail(frame)) Focal_relayout(frame);
    }
    return 0;
}

static __attribute__((noinline)) void rail(struct section_frame *frame,
                                           const struct Focal_Theme *theme)
{
    /* The rail is the column's material. The section in view sits on the
     * chosen plate, never in the mark color: that marks a control's choice. */
    struct Focal_MaterialOptions plain = theme->material;
    plain.mark_chosen = 0;
    const struct Focal_Material column = Focal_Material_surface(theme->material, FOCAL_SURFACE_COLUMN);
    const struct Focal_Material chosen = Focal_Material_surface(plain, FOCAL_SURFACE_CHOSEN);
    const struct Focal_Material focus = Focal_Material_surface(theme->material, FOCAL_SURFACE_FOCUS);
    const Clay_Color accent = Focal_Material_surface(theme->material, FOCAL_SURFACE_ACCENT).fill;
    const Clay_Color ring = Focal_Material_surface(theme->material, FOCAL_SURFACE_POPUP).fill;
    const int railed = on_rail(frame);
    const struct Focal_FocusGroupProps group = {
        .preferred = rail_element(frame->control_id, frame->props.initial_section),
        .dial = FOCAL_FOCUS_DIAL_ROWS,
        .on_focus = rail_focus, .leave = rail_leave, .on_event = rail_event, .context = frame,
    };
    CLAY(FOCAL_ID("rail"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(RAIL_WIDTH), CLAY_SIZING_GROW(0)}},
        FOCAL_MATERIAL_FILL(column), .border = column.edge,
    }) {
        struct Focal_FocusGroup *plates = Focal_FocusGroup_open((Clay_ElementId){.id = frame->rail_id},
            &group, (Clay_LayoutConfig){
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER},
                .padding = {.top = RAIL_TOP}, .childGap = RAIL_GAP});
        /* Once the rail has had focus, a removed section's plate gives it
         * to the fallback. */
        if (plates && plates->remembered && find_section(frame, frame->props.fallback_section) >= 0)
            plates->props.preferred = rail_element(frame->control_id, frame->props.fallback_section);
        for (unsigned int i = 0; i < frame->props.count; ++i) {
            const struct Focal_SectionFrameSection *section = &frame->props.sections[i];
            const int lit = Focal_focused(rail_element(frame->control_id, section->id));
            const int visible = !railed && frame->visible == section->id;
            FOCAL_KEYED(section->id) {
                const Clay_ElementId plate = {.id = rail_element(frame->control_id, section->id)};
                CLAY(plate, {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(RAIL_PLATE), CLAY_SIZING_FIXED(RAIL_PLATE)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                    /* The section in view sits on a plate; on the rail it is outlined too. */
                    .backgroundColor = lit || visible ? chosen.fill : (Clay_Color){0},
                    .border = lit ? focus.edge : (Clay_BorderElementConfig){{0}},
                    .cornerRadius = Focal_Material_corners(theme->material, 14),
                    .interactive = true, .focusable = true,
                }) {
                    if (section->icon) CLAY(FOCAL_ID("glyph"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(RAIL_ICON), CLAY_SIZING_FIXED(RAIL_ICON)}},
                        .image = {.imageData = (void *)(uintptr_t)section->icon},
                        .backgroundColor = theme->text,
                    }) {}
                    /* The changed dot, ringed in the dark of a popup to stand off the plate. */
                    if (section->changed) CLAY(FOCAL_ID("changed"), {
                        .layout = {.sizing = {CLAY_SIZING_FIXED(RAIL_DOT + 2 * RAIL_RING),
                                              CLAY_SIZING_FIXED(RAIL_DOT + 2 * RAIL_RING)}},
                        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                     .offset = {RAIL_PLATE - RAIL_DOT - 5 - RAIL_RING, 5 - RAIL_RING}},
                        .backgroundColor = accent, .border = {.color = ring, .width = CLAY_BORDER_ALL(RAIL_RING)},
                        .cornerRadius = CLAY_CORNER_RADIUS(RAIL_DOT / 2.0f + RAIL_RING),
                    }) {}
                }
            }
        }
        Focal_FocusGroup_close();
    }
}

static void cell(const struct section_frame *frame, const struct Focal_SectionFrameRow *row,
                 unsigned int column, unsigned int count)
{
    const struct Focal_SectionFrameDelegate *delegate = frame->props.delegate;
    const uint32_t id = row->cells[column];
    const uint32_t target = stop(row, column);
    const Clay_ElementId element = {.id = stop_element(frame->control_id, id)};
    const uint16_t width = count > 1 ? row->widths[column] : 0;
    CLAY(element, {
        .layout = {.sizing = {width ? CLAY_SIZING_FIXED(width) : CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
        .interactive = target != 0 || delegate->gesture != 0,
        .focusable = target != 0,
    }) {
        if (delegate->gesture) {
            (void)Focal_Gesture_attach(element.id, FOCAL_GESTURE_TAP, 0, cell_tap, (void *)frame);
            (void)Focal_Gesture_attach(element.id, FOCAL_GESTURE_PAN, 0, cell_pan, (void *)frame);
        }
        if (target && delegate->hold)
            (void)Focal_Gesture_attach(element.id, FOCAL_GESTURE_LONG_PRESS, 0, cell_hold, (void *)frame);
        delegate->draw(frame->props.context, id, target && Focal_focused(element.id));
    }
}

static __attribute__((noinline)) void sections(struct section_frame *frame,
                                               const struct Focal_Theme *theme)
{
    const struct Focal_Material divider = Focal_Material_surface(theme->material, FOCAL_SURFACE_DIVIDER);
    const struct Focal_FocusGroupProps group = {
        .preferred = stop_element(frame->control_id, frame->props.initial_stop),
        .on_focus = stops_focus, .leave = hold_edge, .on_event = stops_event,
        .on_select = stops_select, .context = frame,
    };
    struct Focal_FocusGroup *stops = Focal_FocusGroup_open((Clay_ElementId){.id = frame->stops_id},
        &group, (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                                    .layoutDirection = CLAY_TOP_TO_BOTTOM});
    /* Once a stop has had focus, a removed stop gives it to the fallback. */
    if (stops && stops->remembered && has_stop(frame, frame->props.fallback_stop))
        stops->props.preferred = stop_element(frame->control_id, frame->props.fallback_stop);
    for (unsigned int i = 0; i < frame->props.count; ++i) {
        const struct Focal_SectionFrameSection *section = &frame->props.sections[i];
        FOCAL_KEYED(section->id) {
            CLAY(FOCAL_ID("section"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = section->gap,
                           .padding = {.top = section->top, .bottom = section->bottom}},
                .border = section->divider ? divider.edge : (Clay_BorderElementConfig){{0}},
            }) {
                if (section->divider) Focal_Material_lines(divider, 0);
                for (unsigned int r = 0; r < section->count; ++r) {
                    const struct Focal_SectionFrameRow *row = &section->rows[r];
                    CLAY(FOCAL_IDI("row", r), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(row->height)},
                                   .childGap = row->gap},
                    }) {
                        const unsigned int count = cell_count(row);
                        for (unsigned int c = 0; c < count; ++c)
                            FOCAL_KEYED(row->cells[c]) cell(frame, row, c, count);
                    }
                }
            }
        }
    }
    if (frame->props.trailing_space) CLAY(FOCAL_ID("bottom"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(frame->props.trailing_space)}},
    }) {}
    Focal_FocusGroup_close();
}

void Focal_SectionFrame(struct Focal_SectionFrameProps props)
{
    if (!props.count || !props.delegate || !props.delegate->draw) return;
    FOCAL_COMPONENT(SectionFrame) {
        struct section_frame *frame = FOCAL_STATE(struct section_frame);
        const struct Focal_Theme *theme = Focal_theme();
        if (!frame || !theme) return;
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("frame");
        const Clay_ElementId scroll = FOCAL_ID("scroll"), content = FOCAL_ID("content");
        frame->props = props;
        frame->control_id = id.id;
        frame->rail_id = rail_group(id.id);
        frame->stops_id = stops_group(id.id);
        frame->scroll_id = scroll.id;
        if (find_section(frame, frame->visible) < 0) frame->visible = props.sections[0].id;
        /* The frame enters on the rail when it names a section, else at
         * its first stop; its edges hold the keys. */
        const struct Focal_FocusGroupProps group = {
            .preferred = find_section(frame, props.initial_section) >= 0 ? frame->rail_id : frame->stops_id,
            .takes_focus = 1, .leave = hold_edge, .context = frame,
        };
        const struct Focal_Material column = Focal_Material_surface(theme->material, FOCAL_SURFACE_COLUMN);
        static const struct Focal_ScrollViewStyle style = {0};
        FOCAL_FOCUS_GROUP(id, &group, .sizing = {
            CLAY_SIZING_FIXED(RAIL_WIDTH + COLUMN_WIDTH), CLAY_SIZING_GROW(0)}) {
            rail(frame, theme);
            CLAY(FOCAL_ID("column"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(COLUMN_WIDTH), CLAY_SIZING_GROW(0)},
                           .padding = {.left = COLUMN_INSET, .right = COLUMN_INSET}},
                FOCAL_MATERIAL_FILL(column), .border = column.edge,
            }) {
                struct Focal_ScrollView *view = Focal_ScrollView_open(scroll, &style,
                    (Clay_LayoutConfig){.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}});
                if (view) {
                    FOCAL_LAYER(content, .layout = {
                        .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                        .layoutDirection = CLAY_TOP_TO_BOTTOM}) {
                        if (props.delegate->gesture)
                            (void)Focal_Gesture_attach(content.id, FOCAL_GESTURE_TAP, 0, gap_tap, frame);
                        sections(frame, theme);
                    }
                    Focal_ScrollView_observe(view, content.id);
                    Focal_own(content.id, 0, 0, place, frame);
                    Focal_ScrollView_close();
                }
            }
        }
    }
}
