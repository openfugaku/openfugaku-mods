#include "ValueEditor.h"
#include "components_internal.h"
#include "focal_gesture.h"
#include "VectorIcon.h"
#include "../lib/glyphs/include/x70_glyphs.h"
#include "x70_icons.h"

#include <string.h>

enum {
    FOCAL_TIME_SIGN,
    FOCAL_TIME_HOURS,
    FOCAL_TIME_MINUTES,
    FOCAL_TIME_FIELD_COUNT,
};

struct value_field_action {
    struct Focal_ValueEditorDelegate delegate;
    void *context;
    unsigned int field;
};

static struct value_field_action *field_action(
    unsigned int key, unsigned int field,
    const struct Focal_ValueEditorDelegate *delegate, void *context)
{
    struct value_field_action *action = 0;
    if (Focal_hasContext()) {
        FOCAL_COMPONENT(ValueEditorAction) {
            FOCAL_KEYED(key) {
                action = FOCAL_STATE(struct value_field_action);
                if (action) {
                    action->delegate = delegate ? *delegate :
                        (struct Focal_ValueEditorDelegate){0};
                    action->context = context;
                    action->field = field;
                }
            }
        }
    }
    return action;
}

static int field_tapped(void *context, const struct Focal_Gesture *gesture)
{
    const struct value_field_action *action = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED &&
        action->delegate.field_selected)
        action->delegate.field_selected(action->context, action->field);
    return 1;
}

static int disclosure_tapped(void *context, const struct Focal_Gesture *gesture)
{
    const struct value_field_action *action = context;
    if (gesture->phase == FOCAL_GESTURE_SHOULD_RECEIVE) return 1;
    if (gesture->phase == FOCAL_GESTURE_RECOGNIZED &&
        action->delegate.accepted)
        action->delegate.accepted(action->context);
    return 1;
}

static void field_step(void *context, int down)
{
    const struct value_field_action *action = context;
    if (action->delegate.field_step)
        action->delegate.field_step(action->context, action->field,
                                    down ? -1 : 1);
}

static const struct Focal_ScrollArrowDelegate field_arrow_delegate = {
    .selected = field_step,
};

struct value_editor_state {
    struct Focal_ValueEditorDelegate delegate;
    void *context;
};

static void list_arrow_selected(void *context, int down)
{
    struct value_editor_state *state = context;
    if (state->delegate.scroll_arrow)
        state->delegate.scroll_arrow(state->context, down);
}

static const struct Focal_ScrollArrowDelegate list_arrow_delegate = {
    .selected = list_arrow_selected,
};

static Clay_String decimal_text(char *buffer, unsigned int value)
{
    unsigned int length = 0;
    char reverse[3];
    do {
        reverse[length++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && length < sizeof reverse);
    buffer[0] = length > 1 ? reverse[1] : '0';
    buffer[1] = reverse[0];
    buffer[2] = '\0';
    return (Clay_String){.length = 2, .chars = buffer};
}

static Clay_String time_field_value(const struct Focal_Control *control,
                                    unsigned int field)
{
    char *buffer = Focal_layoutText(3);
    if (!buffer) return (Clay_String){0};
    if (field == FOCAL_TIME_HOURS)
        return decimal_text(buffer, (unsigned int)control->hours);
    return decimal_text(buffer, (unsigned int)control->minutes);
}

static void editor_field(const struct Focal_Theme *theme,
                         unsigned int index, Clay_String value,
                         unsigned int value_vector, int focused,
                         int arrows, struct value_field_action *action)
{
    Clay_Color text_color = theme->text;
    Clay_Color background = focused ? theme->focus_bar : (Clay_Color){0};

    CLAY(FOCAL_IDI("focalized-ui-editor-field", index), {
        .layout = {
            .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                               .y = CLAY_ALIGN_Y_CENTER},
        },
    }) {
        if (arrows) FOCAL_KEYED(index) FOCAL_SCROLL_ARROW(
            .visible = focused,
            .delegate = action && action->delegate.field_step ?
                &field_arrow_delegate : 0,
            .context = action,
        );
        CLAY(FOCAL_IDI("focalized-ui-editor-field-value", index), {
            .layout = {
                .sizing = {CLAY_SIZING_FIT(0),
                           CLAY_SIZING_FIXED(theme->value_field_height)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .padding = {theme->value_field_padding_horizontal,
                            theme->value_field_padding_horizontal, 0, 0},
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                   .y = CLAY_ALIGN_Y_CENTER},
            },
            .backgroundColor = background,
            .interactive = true,
            .cornerRadius = CLAY_CORNER_RADIUS(theme->value_field_corner_radius),
        }) {
            const Clay_ElementId field_id = FOCAL_IDI("focalized-ui-editor-field-value", index);
            if (action && action->delegate.field_selected && Focal_hasContext())
                (void)Focal_Gesture_attach(field_id.id, FOCAL_GESTURE_TAP, 0,
                                           field_tapped, action);
            if (value_vector) {
                FOCAL_VECTOR_ICON(.id = value_vector,
                                  .width = theme->text_size * 3u / 2u,
                                  .height = theme->text_size,
                                  .color = text_color);
            } else {
                CLAY_TEXT(value, CLAY_TEXT_CONFIG({
                    .fontSize = theme->text_size,
                    .textColor = text_color,
                    .wrapMode = CLAY_TEXT_WRAP_NONE,
                    .textAlignment = CLAY_TEXT_ALIGN_CENTER,
                }));
            }
        }
        if (arrows) FOCAL_KEYED(index) FOCAL_SCROLL_ARROW(
            .down = 1, .visible = focused,
            .delegate = action && action->delegate.field_step ?
                &field_arrow_delegate : 0,
            .context = action,
        );
    }
}

static void zone_row(const struct Focal_Row *row,
                     const struct Focal_Theme *theme, unsigned int index)
{
    Clay_String label = Focal_modelString(&row->label);
    Clay_String value = Focal_modelString(&row->value);
    struct Focal_ResolvedAsset asset = {0};
    Clay_String icon_text = {0};
    if (Focal__resolveAsset(theme, row->label_role, &asset) &&
        asset.kind == FOCAL_ASSET_KIND_GLYPH) {
        char *buffer = Focal_layoutText(5);
        if (buffer) icon_text = (Clay_String){
            .length = x70_utf8_encode(buffer, asset.id),
            .chars = buffer,
        };
    }

    CLAY(FOCAL_IDI("focalized-ui-editor-zone-row", index), {
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0),
                       CLAY_SIZING_FIXED(Focal_Row_height(theme, Clay_GetLayoutDimensions().height))},
            .layoutDirection = CLAY_LEFT_TO_RIGHT,
            .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
            .childGap = theme->value_gap,
        },
        .backgroundColor = theme->background,
    }) {
        CLAY(FOCAL_IDI("focalized-ui-editor-zone-leading-space", index), {
            .layout = {
                .sizing = {CLAY_SIZING_FIXED(theme->row_padding_left),
                           CLAY_SIZING_GROW(0)},
            },
        }) {}
        CLAY(FOCAL_IDI("focalized-ui-editor-zone-icon-column", index), {
            .layout = {
                .sizing = {CLAY_SIZING_FIXED(theme->icon_column_width),
                           CLAY_SIZING_GROW(0)},
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                   .y = CLAY_ALIGN_Y_CENTER},
            },
        }) {
            if (icon_text.length)
                CLAY_TEXT(icon_text, CLAY_TEXT_CONFIG({
                    .fontSize = theme->icon_size,
                    .textColor = theme->text,
                    .wrapMode = CLAY_TEXT_WRAP_NONE,
                }));
        }
        if (label.length) {
            CLAY(FOCAL_IDI("focalized-ui-editor-zone-label", index), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
            }) {
                CLAY_TEXT(label, CLAY_TEXT_CONFIG({
                    .fontSize = theme->text_size,
                    .textColor = theme->text,
                    .wrapMode = CLAY_TEXT_WRAP_NONE,
                }));
            }
        }
        CLAY(FOCAL_IDI("focalized-ui-editor-zone-spacer", index), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}},
        }) {}
        if (value.length) {
            CLAY(FOCAL_IDI("focalized-ui-editor-zone-time", index), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
            }) {
                CLAY_TEXT(value, CLAY_TEXT_CONFIG({
                    .fontSize = theme->text_size,
                    .textColor = theme->text,
                    .wrapMode = CLAY_TEXT_WRAP_NONE,
                    .textAlignment = CLAY_TEXT_ALIGN_RIGHT,
                }));
            }
        }
    }
}

static void zone_separator(unsigned int index, const struct Focal_Theme *theme)
{
    CLAY(FOCAL_IDI("focalized-ui-editor-zone-separator", index), {
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->row_gap)},
        },
        .backgroundColor = theme->separator,
    }) {}
}

static void time_difference_editor(const struct Focal_ListPage *page,
                                   const struct Focal_Theme *theme,
                                   const struct Focal_ValueEditorDelegate *delegate,
                                   void *context)
{
    const struct Focal_Control *control = &page->value_list.control;
    unsigned int field;
    CLAY(FOCAL_ID("value-editor"), {
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .padding = {theme->content_padding_left, theme->content_padding_right,
                        0, 0},
        },
        .backgroundColor = theme->background,
    }) {
        CLAY(FOCAL_ID("editor-zone-rows"), {
            .layout = {
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
            },
        }) {
            for (field = 0; field < 2 && field < page->row_count; ++field) {
                zone_row(&page->rows[field], theme, field);
                zone_separator(field, theme);
            }
        }
        CLAY(FOCAL_ID("editor-control-area"), {
            .layout = {
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                   .y = CLAY_ALIGN_Y_CENTER},
            },
        }) {
            CLAY(FOCAL_ID("editor-fields"), {
                .layout = {
                    .sizing = {
                        CLAY_SIZING_PERCENT(
                            (float)theme->value_editor_group_width_percent / 100.0f),
                        CLAY_SIZING_GROW(0),
                    },
                    .layoutDirection = CLAY_LEFT_TO_RIGHT,
                    .childGap = theme->value_gap,
                    .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                },
            }) {
                for (field = 0; field < FOCAL_TIME_FIELD_COUNT; ++field) {
                    Clay_String value;
                    if (field == FOCAL_TIME_SIGN)
                        value = control->sign ? CLAY_STRING("-") :
                            CLAY_STRING("+");
                    else
                        value = time_field_value(control, field);
                    FOCAL_KEYED(field) {
                        editor_field(theme, field, value, 0,
                                     control->field_cursor == (int)field, 1,
                                     field_action(field, field, delegate, context));
                    }
                    if (field == FOCAL_TIME_HOURS) {
                        CLAY(FOCAL_ID("editor-time-separator"), {
                            .layout = {
                                .sizing = {CLAY_SIZING_FIT(theme->text_size),
                                           CLAY_SIZING_GROW(0)},
                                .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                   .y = CLAY_ALIGN_Y_CENTER},
                            },
                        }) {
                            CLAY_TEXT(CLAY_STRING(":"), CLAY_TEXT_CONFIG({
                                .fontSize = theme->text_size,
                                .textColor = theme->text,
                                .wrapMode = CLAY_TEXT_WRAP_NONE,
                                .textAlignment = CLAY_TEXT_ALIGN_CENTER,
                            }));
                        }
                    }
                }
            }
        }
    }
}

void Focal_ValueEditor(struct Focal_ValueEditorProps props)
{
    FOCAL_COMPONENT(ValueEditor) {
        struct value_editor_state local = {0};
        struct value_editor_state *state = Focal_hasContext() ?
            FOCAL_STATE(struct value_editor_state) : &local;
        if (!state) return;
        state->delegate = props.delegate ? *props.delegate :
            (struct Focal_ValueEditorDelegate){0};
        state->context = props.context;
        const struct Focal_ListPage *page = props.page;
        if (page) {
            const struct Focal_Control *control = &page->value_list.control;
            if (control->kind == FOCAL_CONTROL_KIND_TIME_DIFFERENCE &&
                page->row_count >= 2)
                time_difference_editor(page, Focal_theme(), &state->delegate, state);
            else
                FOCAL_LIST_SCREEN(
                    .page = page, .clip_label = 1, .arrows = 1,
                    .arrow_delegate = state->delegate.scroll_arrow ?
                        &list_arrow_delegate : 0,
                    .context = state,
                );
        }
    }
}

void Focal_textSet(struct Focal_Text *out, const char *text)
{
    unsigned int length = 0;
    if (!text) text = "";
    while (length + 1u < sizeof out->utf8 && text[length]) {
        out->utf8[length] = text[length];
        ++length;
    }
    out->utf8[length] = '\0';
}

static Clay_String editor_screen_value(const struct Focal_Editor *editor,
                                      const int *values, unsigned int field)
{
    char *shown = Focal_layoutText(FOCAL_TEXT_BYTES);
    if (!shown) return (Clay_String){0};
    editor->format(field, values[field], shown, FOCAL_TEXT_BYTES);
    shown[FOCAL_TEXT_BYTES - 1u] = 0;
    return (Clay_String){.chars = shown, .length = (int32_t)strlen(shown)};
}

static void editor_screen_separator(unsigned int index,
                                    const struct Focal_Editor *editor,
                                    const struct Focal_Theme *theme)
{
    const char *text = editor->separator ? editor->separator(index) : 0;
    Clay_String value;
    if (!text) return;
    value = (Clay_String){.length = (int32_t)strlen(text), .chars = text};
    CLAY(FOCAL_IDI("focalized-ui-editor-separator", index), {
        .layout = {
            .sizing = {CLAY_SIZING_FIT(theme->text_size),
                       CLAY_SIZING_GROW(0)},
            .layoutDirection = CLAY_TOP_TO_BOTTOM,
            .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                               .y = CLAY_ALIGN_Y_CENTER},
        },
    }) {
        CLAY_TEXT(value, CLAY_TEXT_CONFIG({
            .fontSize = theme->text_size,
            .textColor = theme->text,
            .wrapMode = CLAY_TEXT_WRAP_NONE,
            .textAlignment = CLAY_TEXT_ALIGN_CENTER,
        }));
    }
}


struct fixed_page_props {
    const struct Focal_Editor *editor;
    const int *values;
    unsigned int cursor;
    const struct Focal_ValueEditorDelegate *delegate;
    const struct Focal_KeyActionRowDelegate *footer;
    void *context;
};

static Clay_String editor_caption(const struct Focal_Theme *theme, unsigned int resource)
{
    const char *caption = Focal__caption(theme, resource);
    unsigned int length = caption ? (unsigned int)strlen(caption) : 0;
    char *text;
    if (!length || !(text = Focal_layoutText(length + 1u)))
        return (Clay_String){0};
    /* Stock captions share one scratch buffer. Clay retains this text until
     * batching, after other caption lookups (including menu publication). */
    memcpy(text, caption, length + 1u);
    return (Clay_String){.chars = text, .length = (int32_t)length};
}

static void page_heading(unsigned int index, unsigned int resource,
                         unsigned int artwork, const struct Focal_Theme *theme)
{
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    CLAY(FOCAL_IDI("focalized-ui-editor-heading", index), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(style->heading_height)},
                   .childGap = style->heading_gap,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        if (artwork) {
            CLAY(FOCAL_IDI("focalized-ui-editor-heading-artwork", index), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->heading_artwork_width),
                                      CLAY_SIZING_FIXED(style->heading_height)}},
                .backgroundColor = theme->disclosure,
                .image = {.imageData = (void *)(uintptr_t)artwork},
            }) {}
        }
        CLAY_TEXT(editor_caption(theme, resource), CLAY_TEXT_CONFIG({
            .fontSize = (uint16_t)(artwork ? style->heading_artwork_text_size : theme->text_size),
            .textColor = theme->disclosure,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* The focused field's neighboring values decorate it above and below. */
static void wheel_neighbors(const struct fixed_page_props *p, unsigned int field)
{
    const struct Focal_Editor *editor = p->editor;
    const struct Focal_Theme *theme = Focal_theme();
    const Clay_ElementId field_id = FOCAL_IDI("focalized-ui-editor-field-value", field);
    int minimum, maximum;
    editor->range(field, p->values, &minimum, &maximum);
    for (unsigned int i = 0; i < editor->page_layout->wheel_neighbors * 2u; ++i) {
        int distance = (int)(i / 2u) + 1;
        int offset = i % 2u ? -distance : distance;
        int value = p->values[field] - offset;
        int count = maximum - minimum + 1;
        if (count <= 1) continue;
        if (editor->page_layout->columns) {
            /* No value twice: the one half a wheel away stands on the side the wheel does not turn over. */
            const int above = p->values[field] - minimum + distance < count;
            if (distance * 2 > count || (distance * 2 == count && above != (offset < 0))) continue;
        }
        value = minimum + ((value - minimum) % count + count) % count;
        char *text = Focal_layoutText(16);
        if (!text) continue;
        editor->format(field, value, text, 16);
        Clay_String neighbor = {.chars = text, .length = (int32_t)strlen(text)};
        unsigned int value_vector = editor->value_vector ?
            editor->value_vector(field, value) : 0;
        FOCAL_KEYED(i) {
            CLAY(FOCAL_IDI("focalized-ui-editor-wheel-neighbor", i), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
                .floating = {.parentId = field_id.id,
                    .offset = {.y = (offset > 0 ? 1 : -1) * (distance == 1 ?
                        theme->value_editor.wheel_near : theme->value_editor.wheel_far)},
                    .attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                     .parent = CLAY_ATTACH_POINT_CENTER_CENTER},
                    .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID},
            }) {
                if (value_vector) {
                    FOCAL_VECTOR_ICON(.id = value_vector,
                                      .width = theme->text_size * 3u / 2u,
                                      .height = theme->text_size,
                                      .color = theme->text);
                } else {
                    CLAY_TEXT(neighbor, CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                        .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
    }
}

/* One field with its unit; the focused field shows its wheel, which floats
 * on the field's value element and so names it in the same keyed scope. */
static void page_field(const struct fixed_page_props *p, unsigned int field)
{
    const struct Focal_Theme *theme = Focal_theme();
    const char *unit = p->editor->separator ? p->editor->separator(field) : 0;
    FOCAL_KEYED(field) {
        CLAY(FOCAL_IDI("focalized-ui-editor-position", field), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(theme->value_field_height)},
                       .childGap = theme->value_editor.unit_gap,
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            editor_field(theme, field, editor_screen_value(p->editor, p->values, field),
                         p->editor->value_vector ?
                             p->editor->value_vector(field, p->values[field]) : 0,
                         p->cursor == field, 0,
                         field_action(field, field, p->delegate, p->context));
            if (unit) {
                Clay_String text = {.chars = unit, .length = (int32_t)strlen(unit)};
                CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                    .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
        if (p->cursor == field) wheel_neighbors(p, field);
    }
}

/* The › that accepts the page decorates the end of the first fields, so
 * wider values never move the sections. Its touch target is larger than its
 * artwork. */
static void page_disclosure(const struct Focal_Theme *theme,
                            struct value_field_action *action)
{
    CLAY(FOCAL_ID("focalized-ui-editor-disclosure-image"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(theme->disclosure_size),
                              CLAY_SIZING_FIXED(theme->disclosure_size)}},
        .floating = {.offset = {.x = theme->value_gap},
                     .attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_CENTER,
                                      .parent = CLAY_ATTACH_POINT_RIGHT_CENTER},
                     .attachTo = CLAY_ATTACH_TO_PARENT},
        .backgroundColor = theme->disclosure,
        .image = {.imageData = (void *)(uintptr_t)X70_ICON_DISCLOSURE},
    }) {
            if (action && action->delegate.accepted && Focal_hasContext())
                (void)Focal_Gesture_attach(FOCAL_ID("focalized-ui-editor-disclosure").id,
                    FOCAL_GESTURE_TAP, 0, disclosure_tapped, action);
        CLAY(FOCAL_ID("focalized-ui-editor-disclosure"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE),
                                  CLAY_SIZING_FIXED(FOCAL_CHEVRON_TOUCH_SIZE)}},
            .floating = {.attachPoints = {.element = CLAY_ATTACH_POINT_CENTER_CENTER,
                                          .parent = CLAY_ATTACH_POINT_CENTER_CENTER},
                         .attachTo = CLAY_ATTACH_TO_PARENT},
            .interactive = true,
        }) {}
    }
}

/* A row of fields; the first row ends with the page's ›. */
static void page_fields(const struct fixed_page_props *p, unsigned int index,
                        unsigned int first, unsigned int count, unsigned short inset)
{
    CLAY(FOCAL_IDI("focalized-ui-editor-section-fields", index), {
        .layout = {.padding = {inset, 0, 0, 0}, .childGap = Focal_theme()->value_gap,
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        for (unsigned int field = first; field < first + count &&
             field < p->editor->field_count; ++field) {
            if (p->editor->page_layout->columns && field > first &&
                p->editor->group_index[field] != p->editor->group_index[field - 1u])
                CLAY(FOCAL_IDI("focalized-ui-editor-column-gap", field), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(Focal_theme()->value_editor_group_gap / 2u),
                                          CLAY_SIZING_FIXED(1)}},
                }) {}
            page_field(p, field);
        }
        if (!index && p->editor->page_layout->disclosure)
            FOCAL_KEYED("disclosure") {
                page_disclosure(Focal_theme(), field_action(UINT32_MAX, 0,
                    p->delegate, p->context));
            }
    }
}

/* A section: its heading above a row of fields, centered under the heading
 * or inset from its start. */
static void page_section(const struct fixed_page_props *p, unsigned int index,
                         unsigned int first)
{
    const struct Focal_EditorSection *section = &p->editor->page_layout->sections[index];
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    CLAY(FOCAL_IDI("focalized-ui-editor-section", index), {
        .layout = {.sizing = {section->centered ? CLAY_SIZING_FIT(0) : CLAY_SIZING_GROW(0),
                              CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                   .childGap = style->field_top,
                   .childAlignment = {.x = section->centered ? CLAY_ALIGN_X_CENTER :
                                           CLAY_ALIGN_X_LEFT}},
    }) {
        page_heading(index, section->heading, section->artwork, theme);
        page_fields(p, index, first, section->fields,
                    section->centered ? 0 : style->field_inset);
    }
}

static void page_divider(const struct Focal_Theme *theme)
{
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    CLAY(FOCAL_ID("focalized-ui-editor-divider-space"), {
        .layout = {.padding = {style->section_gap, style->section_gap, style->divider_top, 0}},
    }) {
        CLAY(FOCAL_ID("focalized-ui-editor-divider"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(style->divider_width),
                                  CLAY_SIZING_FIXED(style->divider_height)}},
            .backgroundColor = theme->separator,
        }) {}
    }
}

/* Text before the first field or after the last one of a page of columns. */
static void column_text(Clay_String text, Clay_Color color)
{
    if (!text.length) return;
    CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = Focal_theme()->text_size, .textColor = color,
                                      .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

/* Columns of one width between the title and the footer, a divider between them: each heading at the top and
 * its fields in the middle, where the focused field's wheel has room above and below. */
static void page_columns(const struct fixed_page_props *p)
{
    const struct Focal_EditorPageLayout *layout = p->editor->page_layout;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    unsigned int first = 0, headings = 0;
    for (unsigned int i = 0; i < layout->columns; ++i) headings |= layout->sections[i].heading;
    CLAY(FOCAL_ID("focalized-ui-editor-columns"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {
        for (unsigned int i = 0; i < layout->columns && i < FOCAL_EDITOR_SECTIONS; ++i) {
            const struct Focal_EditorSection *section = &layout->sections[i];
            if (i) CLAY(FOCAL_IDI("focalized-ui-editor-column-divider", i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->divider_width), CLAY_SIZING_GROW(0)},
                           .padding = {0, 0, style->divider_top, style->divider_top}},
            }) {
                CLAY(FOCAL_IDI("focalized-ui-editor-column-divider-line", i), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                    .backgroundColor = theme->separator,
                }) {}
            }
            CLAY(FOCAL_IDI("focalized-ui-editor-column", i), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM,
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER}},
            }) {
                if (section->heading) page_heading(i, section->heading, section->artwork, theme);
                else if (headings) CLAY(FOCAL_IDI("focalized-ui-editor-column-top", i), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->heading_height)}},
                }) {}
                CLAY(FOCAL_IDI("focalized-ui-editor-column-fields", i), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .childGap = theme->value_gap,
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                }) {
                    if (!i && layout->lead)
                        column_text((Clay_String){.chars = layout->lead, .length = (int32_t)strlen(layout->lead)},
                                    theme->text);
                    page_fields(p, i, first, section->fields, 0);
                    if (i + 1u == layout->columns && layout->caption) {
                        CLAY(FOCAL_ID("focalized-ui-editor-column-caption-gap"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->value_editor_group_gap / 2u),
                                                  CLAY_SIZING_FIXED(1)}},
                        }) {}
                        column_text(editor_caption(theme, layout->caption), theme->text);
                    }
                }
            }
            first += section->fields;
        }
    }
    if (layout->detail) {
        char *text = Focal_layoutText(FOCAL_TEXT_BYTES);
        CLAY(FOCAL_ID("focalized-ui-editor-column-detail"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->heading_height)},
                       .childGap = style->detail_gap,
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            if (layout->detail_resource) column_text(editor_caption(theme, layout->detail_resource), theme->disclosure);
            if (text) {
                layout->detail(p->values, text, FOCAL_TEXT_BYTES);
                column_text((Clay_String){.chars = text, .length = (int32_t)strlen(text)}, theme->text);
            }
        }
    }
    /* The footer's bar floats over the page's bottom. */
    CLAY(FOCAL_ID("focalized-ui-editor-column-foot"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->title_height)}},
    }) {}
}

/* ---- Columns of lists ---------------------------------------------------------------------------- */

enum { LIST_TEXT = 24, LIST_NEIGHBORS = 2 };

static void list_text(Clay_String text, uint16_t size, Clay_Color ink)
{
    if (text.length) CLAY_TEXT(text, CLAY_TEXT_CONFIG({.fontSize = size, .textColor = ink,
                                                       .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

static Clay_String list_value(const struct fixed_page_props *p, unsigned int field, int value)
{
    char *text = Focal_layoutText(LIST_TEXT);
    if (!text) return (Clay_String){0};
    p->editor->format(field, value, text, LIST_TEXT);
    return (Clay_String){.chars = text, .length = (int32_t)strlen(text)};
}

static Clay_String list_line(const struct fixed_page_props *p, enum Focal_EditorLine line)
{
    const struct Focal_EditorLists *lists = p->editor->page_layout->lists;
    char *text = lists->text ? Focal_layoutText(FOCAL_TEXT_BYTES) : 0;
    if (!text) return (Clay_String){0};
    text[0] = 0;
    lists->text(line, p->values, text, FOCAL_TEXT_BYTES);
    return (Clay_String){.chars = text, .length = (int32_t)strlen(text)};
}

/* The value `distance` places above (`direction` -1) or below the held one: the wheel turns over at its ends,
 * and a wheel with no other value that far away has none there. */
static int list_neighbor(const struct fixed_page_props *p, unsigned int field, int direction, int distance,
                         int *value)
{
    int minimum, maximum, count;
    p->editor->range(field, p->values, &minimum, &maximum);
    count = maximum - minimum + 1;
    if (distance * 2 > count) return 0;
    /* Two values stand once each: the other on the side the wheel does not turn over. */
    if (count == 2 && (p->values[field] == minimum) != (direction < 0)) return 0;
    *value = minimum + ((p->values[field] - direction * distance - minimum) % count + count) % count;
    return 1;
}

static float list_width(const struct fixed_page_props *p, unsigned int field)
{
    const struct Focal_Theme *theme = Focal_theme();
    Clay_TextElementConfig font = {.fontSize = theme->text_size, .wrapMode = CLAY_TEXT_WRAP_NONE};
    int value[3];
    float width = 0;
    value[0] = p->values[field];
    p->editor->range(field, p->values, &value[1], &value[2]);
    for (unsigned int i = 0; i < 3; ++i) {
        const Clay_String text = list_value(p, field, value[i]);
        const float wide = text.length ? Focal_measureText((Clay_StringSlice){.chars = text.chars,
            .baseChars = text.chars, .length = text.length}, &font).width : 0;
        if (wide > width) width = wide;
    }
    width = (float)(int)(width + 0.99f) + 2.0f * (float)theme->value_editor.list_padding;
    return width > (float)theme->value_editor.list_pitch ? width : (float)theme->value_editor.list_pitch;
}

/* The focused field's values on one side of its held one, in the box they share with it. */
static void list_side(const struct fixed_page_props *p, unsigned int field, float width, int direction)
{
    const struct Focal_EditorLists *lists = p->editor->page_layout->lists;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    int values[LIST_NEIGHBORS], rows = 0;
    while (rows < LIST_NEIGHBORS && rows < p->editor->page_layout->wheel_neighbors &&
           list_neighbor(p, field, direction, rows + 1, &values[rows])) ++rows;
    if (!rows) return;
    CLAY(FOCAL_IDI("focalized-ui-editor-list", direction > 0), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.parentId = FOCAL_IDI("focalized-ui-editor-field-value", field).id,
                     .attachPoints = {.element = direction < 0 ? CLAY_ATTACH_POINT_LEFT_BOTTOM : CLAY_ATTACH_POINT_LEFT_TOP,
                                      .parent = direction < 0 ? CLAY_ATTACH_POINT_LEFT_TOP : CLAY_ATTACH_POINT_LEFT_BOTTOM},
                     .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID},
        .backgroundColor = style->list_background,
        .border = {.color = style->list_border,
                   .width = {.left = 1, .right = 1, .top = direction < 0, .bottom = direction > 0}},
    }) {
        for (int i = 0; i < rows; ++i) {
            const int value = values[direction < 0 ? rows - 1 - i : i];
            CLAY(FOCAL_IDI("focalized-ui-editor-list-row", (unsigned int)((direction > 0) * LIST_NEIGHBORS + i)), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->list_pitch)},
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            }) {
                list_text(list_value(p, field, value), theme->text_size,
                          !lists->offered || lists->offered(field, value) ? theme->text : theme->text_disabled);
            }
        }
    }
}

/* Another field is that way. Among other fields of its column the arrow stands a line higher, where only the
 * focused one has a box. */
static void list_arrow(unsigned int field, int right, int among)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    const float away = among ? 2.0f : ((float)style->list_side - (float)style->list_arrow) / 2.0f;
    CLAY(FOCAL_IDI("focalized-ui-editor-list-arrow", right), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(style->list_arrow), CLAY_SIZING_FIXED(style->list_arrow)}},
        .floating = {.parentId = FOCAL_IDI("focalized-ui-editor-field-value", field).id,
                     .offset = {.x = right ? away : -away, .y = among ? -(float)style->list_pitch : 0.0f},
                     .attachPoints = {.element = right ? CLAY_ATTACH_POINT_LEFT_CENTER : CLAY_ATTACH_POINT_RIGHT_CENTER,
                                      .parent = right ? CLAY_ATTACH_POINT_RIGHT_CENTER : CLAY_ATTACH_POINT_LEFT_CENTER},
                     .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID},
    }) {
        FOCAL_VECTOR_ICON(.id = right ? X70_ICON_CARET_RIGHT : X70_ICON_CARET_LEFT, .width = style->list_arrow,
                          .height = style->list_arrow, .color = theme->text);
    }
}

/* A field's box with its held value, `width` wide, and the field's unit after it. */
static void list_field(const struct fixed_page_props *p, unsigned int field, float width, int among)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    const int focused = p->cursor == field;
    const char *unit = p->editor->separator ? p->editor->separator(field) : 0;
    FOCAL_KEYED(field) {
        const Clay_ElementId box = FOCAL_IDI("focalized-ui-editor-field-value", field);
        struct value_field_action *action = field_action(field, field, p->delegate, p->context);
        if (action && action->delegate.field_selected && Focal_hasContext())
            (void)Focal_Gesture_attach(box.id, FOCAL_GESTURE_TAP, 0, field_tapped, action);
        CLAY(box, {
            .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(style->list_pitch)},
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = focused ? theme->focus_bar : style->list_background,
            .border = {.color = style->list_border, .width = {1, 1, !focused, !focused, 0}},
            .interactive = true,
        }) {
            list_text(list_value(p, field, p->values[field]), theme->text_size, theme->text);
            if (focused) CLAY(FOCAL_ID("focalized-ui-editor-list-bar"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(theme->focus_stripe_width),
                                      CLAY_SIZING_FIXED(style->list_pitch)}},
                .floating = {.attachPoints = {.element = CLAY_ATTACH_POINT_LEFT_TOP,
                                              .parent = CLAY_ATTACH_POINT_LEFT_TOP},
                             .attachTo = CLAY_ATTACH_TO_PARENT},
                .backgroundColor = Focal_Theme_accent(theme, p->editor->page_layout->lists->accent),
            }) {}
        }
        if (unit) list_text((Clay_String){.chars = unit, .length = (int32_t)strlen(unit)}, theme->text_size,
                            theme->text);
        if (focused) {
            list_side(p, field, width, -1);
            list_side(p, field, width, 1);
            if (field) list_arrow(field, 0, among);
            if (field + 1u < p->editor->field_count) list_arrow(field, 1, among);
        }
    }
}

static void list_heading(const struct Focal_EditorSection *section, unsigned int index)
{
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_IDI("focalized-ui-editor-heading", index), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->value_editor.heading_height)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        if (section->mark)
            list_text((Clay_String){.chars = section->mark, .length = (int32_t)strlen(section->mark)},
                      theme->text_size, theme->disclosure);
        else if (section->heading)
            list_text(editor_caption(theme, section->heading), theme->text_size, theme->disclosure);
    }
}

static void list_column(const struct fixed_page_props *p, unsigned int index, unsigned int first, float width)
{
    const struct Focal_EditorPageLayout *layout = p->editor->page_layout;
    const struct Focal_EditorSection *section = &layout->sections[index];
    const struct Focal_Theme *theme = Focal_theme();
    const int among = section->fields > 1u;
    CLAY(FOCAL_IDI("focalized-ui-editor-column-fields", index), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .childGap = theme->value_gap,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) {
        if (!index && layout->lead)
            column_text((Clay_String){.chars = layout->lead, .length = (int32_t)strlen(layout->lead)}, theme->text);
        for (unsigned int field = first; field < first + section->fields && field < p->editor->field_count; ++field) {
            if (field > first && p->editor->group_index[field] != p->editor->group_index[field - 1u])
                CLAY(FOCAL_IDI("focalized-ui-editor-column-gap", field), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(theme->value_editor_group_gap / 2u),
                                          CLAY_SIZING_FIXED(1)}},
                }) {}
            list_field(p, field, among || (!index && layout->lead) ? list_width(p, field) :
                       (layout->columns > 1u ? width : width / 3.0f) - 2.0f * (float)theme->value_editor.list_side, among);
        }
        if (index + 1u == layout->columns && layout->caption) {
            CLAY(FOCAL_ID("focalized-ui-editor-column-caption-gap"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(theme->value_editor_group_gap / 2u), CLAY_SIZING_FIXED(1)}},
            }) {}
            column_text(editor_caption(theme, layout->caption), theme->text);
        }
    }
}

/* One line of text across the page. */
static void list_page_line(unsigned int index, Clay_String text, unsigned int height, unsigned int size)
{
    CLAY(FOCAL_IDI("focalized-ui-editor-page-line", index), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(height)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
    }) { list_text(text, (uint16_t)size, Focal_theme()->text); }
}

static void list_key(const struct Focal_Theme *theme, const char *key, unsigned int caption)
{
    if (!key || !caption) return;
    list_text((Clay_String){.chars = key, .length = (int32_t)strlen(key)},
              (uint16_t)(theme->guide_height * 3u / 4u), theme->title_text);
    list_text(editor_caption(theme, caption), theme->title_text_size, theme->title_text);
}

static void page_lists(const struct fixed_page_props *p)
{
    const struct Focal_EditorPageLayout *layout = p->editor->page_layout;
    const struct Focal_EditorLists *lists = layout->lists;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    const float width = (Clay_GetLayoutDimensions().width -
                         (float)((layout->columns - 1u) * style->divider_width)) / (float)layout->columns;
    unsigned int first = 0;
    int headings = 0;
    for (unsigned int i = 0; i < layout->columns && i < FOCAL_EDITOR_SECTIONS; ++i)
        headings |= layout->sections[i].heading || layout->sections[i].mark;
    if (lists->head) list_page_line(0, list_line(p, FOCAL_EDITOR_LINE_HEAD), style->head_height, theme->title_text_size);
    CLAY(FOCAL_ID("focalized-ui-editor-columns"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
    }) {
        for (unsigned int i = 0; i < layout->columns && i < FOCAL_EDITOR_SECTIONS; ++i) {
            if (i) CLAY(FOCAL_IDI("focalized-ui-editor-column-divider", i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(style->divider_width), CLAY_SIZING_GROW(0)},
                           .padding = {0, 0, style->divider_top, style->divider_top}},
            }) {
                CLAY(FOCAL_IDI("focalized-ui-editor-column-divider-line", i), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
                    .backgroundColor = theme->separator,
                }) {}
            }
            CLAY(FOCAL_IDI("focalized-ui-editor-column", i), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_GROW(0)},
                           .layoutDirection = CLAY_TOP_TO_BOTTOM},
            }) {
                if (headings) list_heading(&layout->sections[i], i);
                list_column(p, i, first, width);
            }
            first += layout->sections[i].fields;
        }
    }
    if (layout->detail) {
        char *text = Focal_layoutText(FOCAL_TEXT_BYTES);
        CLAY(FOCAL_ID("focalized-ui-editor-column-detail"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->heading_height)},
                       .childGap = style->detail_gap,
                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        }) {
            if (layout->detail_resource) column_text(editor_caption(theme, layout->detail_resource), theme->disclosure);
            if (text) {
                layout->detail(p->values, text, FOCAL_TEXT_BYTES);
                column_text((Clay_String){.chars = text, .length = (int32_t)strlen(text)}, theme->text);
            }
        }
    }
    if (lists->band) {
        CLAY(FOCAL_ID("focalized-ui-editor-band"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(style->band_height)},
                       .padding = {style->band_padding, style->band_padding, 0, 0},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = style->band_background,
        }) {
            list_text(list_line(p, FOCAL_EDITOR_LINE_BAND_LEFT), theme->title_text_size, style->band_text);
            CLAY(FOCAL_ID("focalized-ui-editor-band-space"), {
                .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(1)}},
            }) {}
            list_text(list_line(p, FOCAL_EDITOR_LINE_BAND_RIGHT), theme->title_text_size, style->band_text);
        }
        list_page_line(1, list_line(p, FOCAL_EDITOR_LINE_NOTICE), style->notice_height, style->notice_size);
        list_page_line(2, list_line(p, FOCAL_EDITOR_LINE_NOTICE_LAST), style->notice_height, style->notice_size);
    }
    CLAY(FOCAL_ID("focalized-ui-editor-list-foot"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(theme->guide_height)},
                   .childGap = theme->popup_icon_gap,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = theme->title_background,
    }) {
        list_key(theme, lists->confirm_key, lists->confirm);
        CLAY(FOCAL_ID("focalized-ui-editor-list-foot-gap"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(theme->value_editor_group_gap), CLAY_SIZING_FIXED(1)}},
        }) {}
        list_key(theme, lists->cancel_key, lists->cancel);
    }
}

static void fixed_page_body(const void *props)
{
    const struct fixed_page_props *p = props;
    const struct Focal_Editor *editor = p->editor;
    const struct Focal_EditorPageLayout *layout = editor->page_layout;
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_ValueEditorStyle *style = &theme->value_editor;
    if (layout->columns && layout->lists) {
        page_lists(p);
    } else if (layout->columns) {
        page_columns(p);
    } else if (layout->sections[0].heading) {
        CLAY(FOCAL_ID("focalized-ui-editor-sections"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {style->section_left, style->section_right,
                                   style->heading_top, 0}},
        }) {
            unsigned int first = 0;
            for (unsigned int i = 0; i < FOCAL_EDITOR_SECTIONS && layout->sections[i].fields; ++i) {
                if (i) page_divider(theme);
                page_section(p, i, first);
                first += layout->sections[i].fields;
            }
        }
    } else {
        CLAY(FOCAL_ID("focalized-ui-editor-line"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {style->line_left, 0, style->line_top, 0},
                       .childGap = theme->value_gap,
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            page_fields(p, 0, 0, editor->field_count, 0);
            if (layout->caption)
                CLAY_TEXT(editor_caption(theme, layout->caption), CLAY_TEXT_CONFIG({
                    .fontSize = theme->text_size, .textColor = theme->disclosure,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
        }
    }
    if (!layout->columns && layout->detail && layout->detail_resource) {
        char *text = Focal_layoutText(FOCAL_TEXT_BYTES);
        if (text) {
            layout->detail(p->values, text, FOCAL_TEXT_BYTES);
            CLAY(FOCAL_ID("focalized-ui-editor-detail"), {
                .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                           .padding = {theme->content_padding_left, 0, style->detail_top, 0},
                           .childGap = style->detail_gap},
            }) {
                CLAY_TEXT(editor_caption(theme, layout->detail_resource), CLAY_TEXT_CONFIG({
                    .fontSize = theme->text_size, .textColor = theme->disclosure,
                    .wrapMode = CLAY_TEXT_WRAP_NONE}));
                Clay_String value = {.chars = text, .length = (int32_t)strlen(text)};
                CLAY_TEXT(value, CLAY_TEXT_CONFIG({.fontSize = theme->text_size,
                    .textColor = theme->text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
        }
    }
    FOCAL_KEY_ACTION_ROW(
        .hints = editor->footer_hints, .count = editor->footer_hint_count,
        .placement = FOCAL_KEY_ACTION_BAR, .anchor = FOCAL_ID("page").id,
        .delegate = p->footer, .context = p->context,
    );
}

static void editor_back(void *context)
{
    (void)context;
    struct Focal_Event event = {.kind = FOCAL_BACK, .time_ms = Focal_nowMs()};
    (void)Focal_dispatchCurrent(&event);
}

void Focal_ValueEditor_screen(
    const char *title, const struct Focal_Editor *editor,
    const int values[FOCAL_EDITOR_FIELDS], unsigned int field_cursor,
    const struct Focal_Row *auxiliary_rows, unsigned int auxiliary_row_count,
    Focal_PageFrameFn page_frame, const struct Focal_ValueEditorDelegate *delegate,
    const struct Focal_KeyActionRowDelegate *footer, void *context)
{
    FOCAL_COMPONENT(ValueEditorScreen) {
    const struct Focal_Theme *theme = Focal_theme();
    unsigned int field, line, line_count = 1;
    if (!editor || !editor->field_count ||
        editor->field_count > FOCAL_EDITOR_FIELDS || !editor->format ||
        !values || !theme || auxiliary_row_count > FOCAL_EDITOR_AUXILIARY_ROWS ||
        (auxiliary_row_count && !auxiliary_rows)) return;

    for (field = 0; field < editor->field_count; ++field) {
        if (editor->line_index[field] >= editor->field_count) return;
        if ((unsigned int)editor->line_index[field] + 1u > line_count)
            line_count = (unsigned int)editor->line_index[field] + 1u;
    }

    if (field_cursor >= editor->field_count) field_cursor = 0;

    if (editor->page_layout) {
        struct fixed_page_props props = {
            editor, values, field_cursor, delegate, footer, context,
        };
        if (page_frame) page_frame(editor->title, fixed_page_body, &props);
        else fixed_page_body(&props);
        return;
    }

    FOCAL_LAYER(FOCAL_ID("page"),
        .layout = {
            .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
            .layoutDirection = CLAY_LEFT_TO_RIGHT,
        },
        .backgroundColor = theme->background,
    ) {
        CLAY(FOCAL_ID("column"), {
            .layout = {
                .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
            },
            .backgroundColor = theme->background,
        }) {
            CLAY(FOCAL_ID("title-placement"), {
                .layout = {
                    .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                },
            }) {
                struct Focal_Row caption = {0};
                Focal_textSet(&caption.label, title);
                FOCAL_FULL_PAGE_TITLE(.title = &caption,
                                      .appearance = FOCAL_TITLE_APPEARANCE_FULL_PAGE);
            }
            CLAY(FOCAL_ID("values"), {
                .layout = {
                    .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                    .layoutDirection = CLAY_TOP_TO_BOTTOM,
                    .padding = {theme->content_padding_left,
                                theme->content_padding_right, 0, 0},
                },
                .backgroundColor = theme->background,
            }) {
                if (auxiliary_row_count) {
                    CLAY(FOCAL_ID("focalized-ui-editor-zone-rows"), {
                        .layout = {
                            .sizing = {CLAY_SIZING_GROW(0),
                                       CLAY_SIZING_FIT(0)},
                            .layoutDirection = CLAY_TOP_TO_BOTTOM,
                        },
                    }) {
                        for (field = 0; field < auxiliary_row_count; ++field) {
                            zone_row(&auxiliary_rows[field], theme, field);
                            if (field + 1u < auxiliary_row_count)
                                zone_separator(field, theme);
                        }
                    }
                }
            }
            FOCAL_KEY_ACTION_ROW(
                .hints = editor->footer_hints, .count = editor->footer_hint_count,
                .placement = FOCAL_KEY_ACTION_FOOTER, .delegate = footer, .context = context,
            );
        }
        /* The fields centre on the screen, not in the flow between the zone
         * rows and the footer, so they float on the page. As a layer of the
         * page they slide with it. */
        FOCAL_LAYER(FOCAL_ID("focalized-ui-editor-lines"),
            .layout = {
                .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                .layoutDirection = CLAY_TOP_TO_BOTTOM,
                .childGap = theme->value_gap,
                .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                   .y = CLAY_ALIGN_Y_CENTER},
            },
            .floating = {
                .attachPoints = {
                    .element = CLAY_ATTACH_POINT_CENTER_CENTER,
                    .parent = CLAY_ATTACH_POINT_CENTER_CENTER,
                },
                .attachTo = CLAY_ATTACH_TO_PARENT,
            },
        ) {
            for (line = 0; line < line_count; ++line) {
                CLAY(FOCAL_IDI("focalized-ui-editor-fields", line), {
                    .layout = {
                        .sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_GROW(0)},
                        .layoutDirection = CLAY_LEFT_TO_RIGHT,
                        .childGap = theme->value_gap,
                        .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                           .y = CLAY_ALIGN_Y_CENTER},
                    },
                }) {
                    unsigned int previous_group = 0;
                    int has_previous = 0;
                    for (field = 0; field < editor->field_count; ++field) {
                        if (editor->line_index[field] != line) continue;
                        if (has_previous &&
                            editor->group_index[field] != previous_group) {
                            CLAY(FOCAL_IDI("focalized-ui-editor-group-gap",
                                          line * FOCAL_EDITOR_FIELDS + field), {
                                .layout = {
                                    .sizing = {
                                        CLAY_SIZING_FIXED(theme->value_editor_group_gap),
                                        CLAY_SIZING_GROW(0),
                                    },
                                },
                            }) {}
                        }
                        FOCAL_KEYED(field) {
                            editor_field(theme, field,
                                         editor_screen_value(editor, values, field),
                                         editor->value_vector ?
                                             editor->value_vector(field, values[field]) : 0,
                                         field_cursor == field, 1,
                                         field_action(field, field, delegate, context));
                        }
                        editor_screen_separator(field, editor, theme);
                        previous_group = editor->group_index[field];
                        has_previous = 1;
                    }
                }
            }
        }
        FOCAL_BACK_BUTTON(.on_back = editor_back);
    }
    }
}

#if FOCAL_PREVIEWS
#include "preview/sdk_preview.h"

FOCAL_PREVIEW("Home and travel time",
              .description = "The time difference editor shows home and local time with the hours field selected.", .height = 400) {
    (void)props;
    SDK_PREVIEW_PAGE() {
        static const struct Focal_ListPage page = {
            .row_count = 2,
            .rows = {
                {.label = {.utf8 = "HOME"}, .value = {.utf8 = "09:30"}},
                {.label = {.utf8 = "LOCAL"}, .value = {.utf8 = "14:30"}},
            },
            .value_list = {.control = {
                .kind = FOCAL_CONTROL_KIND_TIME_DIFFERENCE,
                .sign = 0, .hours = 5, .minutes = 0, .field_cursor = 1,
            }},
        };
        FOCAL_TITLE_BAR(.title = {.utf8 = "TIME DIFFERENCE"});
        FOCAL_VALUE_EDITOR(.page = &page);
    }
}
#endif
