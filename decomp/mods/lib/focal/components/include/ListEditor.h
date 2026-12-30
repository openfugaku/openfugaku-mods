#ifndef FOCAL_LIST_EDITOR_H
#define FOCAL_LIST_EDITOR_H

#include "clay.h"
#include <stdint.h>
#include "focal_editor.h"
#include "focal_list_page.h"

struct Focal_Theme;

/* The editor model: its current field page, staged values and focused field. */
struct Focal_ListEditor {
    const struct Focal_Editor *definition;
    int values[FOCAL_EDITOR_FIELDS];
    struct Focal_Row auxiliary_rows[FOCAL_EDITOR_AUXILIARY_ROWS];
    unsigned char auxiliary_row_count, field_cursor, open, accepted;
    /* The pages OK led through (`next` chains); BACK returns to the last. */
    unsigned char earlier_count;
    const struct Focal_Editor *earlier[FOCAL_EDITOR_PAGES - 1];
};

int Focal_ListEditor_open(struct Focal_ListEditor *view,
                           const struct Focal_Editor *editor);
/* Input; each returns 1 when it changed the editor. LEFT (-1) and RIGHT
 * (+1) move between fields, wrapping. */
int Focal_ListEditor_move(struct Focal_ListEditor *view, int delta);
/* Step the focused field `steps` times (UP +1, DOWN -1), keeping every
 * field in range; a dial's steps (`dial`) publish the staged values. */
int Focal_ListEditor_step(struct Focal_ListEditor *view, int steps, int dial);
/* Apply this field page: the next page opens, or the editor closes
 * accepted. A last page whose stock action refuses stays open (0). */
int Focal_ListEditor_accept(struct Focal_ListEditor *view);
/* BACK: the previous chained page, read afresh, or close canceled. */
int Focal_ListEditor_cancel(struct Focal_ListEditor *view);
/* Leaving for playback: apply when the body accepts on playback. */
int Focal_ListEditor_playback(struct Focal_ListEditor *view);
/* Select a field without stepping it. */
int Focal_ListEditor_selectField(struct Focal_ListEditor *view, unsigned int field);
void Focal_ListEditor_layout(const struct Focal_ListEditor *view, Focal_PageFrameFn page);

struct Focal_ListEditorDelegate {
    /* Whether a key that leaves the app is the editor's apply-on-leave key. */
    int (*leaves)(void *context, unsigned int key);
    void (*closed)(void *context, const struct Focal_Editor *editor, int accepted);
    /* The active page and its field values, valid for this callback. */
    void (*observed)(void *context, const struct Focal_Editor *editor,
                     const int *values, unsigned int field);
};

/* The component owns the editor model and receives the opening definition. */
struct Focal_ListEditorProps {
    uint32_t id;
    const struct Focal_Editor *editor;
    Focal_PageFrameFn page;
    const struct Focal_ListEditorDelegate *delegate;
    void *context;
};
void Focal_ListEditor(struct Focal_ListEditorProps props);
#define FOCAL_LIST_EDITOR(...) Focal_ListEditor((struct Focal_ListEditorProps){__VA_ARGS__})

#endif
