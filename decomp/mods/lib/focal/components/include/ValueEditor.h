#ifndef FOCAL_VALUE_EDITOR_H
#define FOCAL_VALUE_EDITOR_H

#include "focal_editor.h"
#include "focal_list_page.h"
#include "ScrollArrow.h"

struct Focal_Theme;
struct Focal_KeyActionRowDelegate;

struct Focal_ValueEditorDelegate {
    void (*field_selected)(void *context, unsigned int field);
    void (*field_step)(void *context, unsigned int field, int delta);
    void (*accepted)(void *context);
    void (*scroll_arrow)(void *context, int down);
};

void Focal_ValueEditor_screen(
    const char *title, const struct Focal_Editor *editor,
    const int values[FOCAL_EDITOR_FIELDS], unsigned int field_cursor,
    const struct Focal_Row *auxiliary_rows, unsigned int auxiliary_row_count,
    Focal_PageFrameFn page, const struct Focal_ValueEditorDelegate *delegate,
    const struct Focal_KeyActionRowDelegate *footer, void *context);

struct Focal_ValueEditorProps {
    const struct Focal_ListPage *page;
    const struct Focal_ValueEditorDelegate *delegate;
    void *context;
};
void Focal_ValueEditor(struct Focal_ValueEditorProps props);
#define FOCAL_VALUE_EDITOR(...) Focal_ValueEditor((struct Focal_ValueEditorProps){__VA_ARGS__})

#endif
