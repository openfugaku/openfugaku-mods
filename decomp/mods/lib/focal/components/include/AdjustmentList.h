#ifndef FOCAL_ADJUSTMENT_LIST_H
#define FOCAL_ADJUSTMENT_LIST_H

/* A column of adjustment rows over live view, after the X100VI's image
 * quality settings: each row a strip of choices or a scale of steps, rows
 * of one setting under one icon. UP and DOWN move between rows; LEFT,
 * RIGHT and the dial step the focused row's value. A finger drags a scale
 * sideways under its needle (a swipe carries on past the release), drags a
 * choice strip as a dial, taps a choice or a step, and scrolls the
 * column vertically. Every change is a request to the app, which keeps the
 * values and answers through the source. */

#include <stdint.h>

#include "clay.h"
#include "Artwork.h"

enum Focal_AdjustmentKind {
    FOCAL_ADJUSTMENT_CHOICES,
    FOCAL_ADJUSTMENT_SCALE,
    FOCAL_ADJUSTMENT_SWITCH,
};

/* One row, read from the source each pass. A row that `continues` the
 * setting above it shares that row's icon cell; its own icon is unused.
 * The icon is artwork resolved by the source. */
struct Focal_AdjustmentRow {
    struct Focal_ResolvedArtwork icon;
    uint8_t continues;
    uint8_t kind;    /* enum Focal_AdjustmentKind */
    uint8_t changed; /* differs from the value the editor opened with */
    uint16_t count;  /* choices, or steps */
    uint16_t current;
    uint16_t zero;   /* a scale's step that means no change */
};

struct Focal_AdjustmentSource {
    void (*row)(const void *context, uint32_t row, struct Focal_AdjustmentRow *out);
    /* A choice is resolved artwork. A scale supplies a caption for each step. */
    void (*choice)(const void *context, uint32_t row, uint32_t index,
                   struct Focal_ResolvedArtwork *out);
};

struct Focal_AdjustmentDelegate {
    /* Focus arrived at row `row`: by a key, or a touch on the row. */
    void (*focused)(void *context, uint32_t row);
    /* Set row `row` to choice or step `value` (within its count). */
    void (*set)(void *context, uint32_t row, uint32_t value);
    /* OK on a choice row: open its list (beside Focal_AdjustmentList_row). */
    void (*open)(void *context, uint32_t row);
    /* OK on any other row. */
    void (*accept)(void *context);
    void (*cancel)(void *context);
    /* A tap on the footer, below the last row. */
    void (*footer_tapped)(void *context);
};

/* Optional marks; the column's look is the theme's. */
enum Focal_AdjustmentOptions {
    /* A vertical stroke between the icons and the rows' controls. */
    FOCAL_ADJUSTMENT_DIVIDER = 1u << 0,
    /* A line between rows. */
    FOCAL_ADJUSTMENT_SEPARATORS = 1u << 1,
    /* The controls only draw; a touch on a row only focuses it. */
    FOCAL_ADJUSTMENT_INERT = 1u << 2,
};

/* `preferred` for a list that does not take focus when declared. */
#define FOCAL_ADJUSTMENT_NO_ROW UINT32_MAX

struct Focal_AdjustmentListProps {
    uint32_t id; /* the caller's name for the list, or 0 */
    const struct Focal_AdjustmentSource *source;
    const struct Focal_AdjustmentDelegate *delegate;
    void *context;
    const char *title;
    uint32_t count;
    /* The row focus enters at, centered when the column opens. The rows are
     * a focus group named by `id` (focal_focus.h): Focal_focus(id, id)
     * gives the list focus. */
    uint32_t preferred;
    float width;     /* 0: the theme's */
    uint32_t mirror; /* a list (its props' id) that scrolls with this one */
    /* Drawn below the last row, `footer_height` tall; it takes no focus. */
    void (*footer)(void *context);
    float footer_height;
    /* Changes when names or artwork change; values are read every pass. */
    uint32_t revision;
    /* Nonzero opts into cached choice widths. Change it when captions/artwork
     * change, including locale-dependent text; values do not. */
    uint32_t geometry_revision;
    uint8_t options; /* enum Focal_AdjustmentOptions */
};

void Focal_AdjustmentList(struct Focal_AdjustmentListProps props);
/* The layer of row `row` in the list named `list` (the props' id). */
uint32_t Focal_AdjustmentList_row(uint32_t list, uint32_t row);

#define FOCAL_ADJUSTMENT_LIST(...) \
    Focal_AdjustmentList((struct Focal_AdjustmentListProps){__VA_ARGS__})

#endif
