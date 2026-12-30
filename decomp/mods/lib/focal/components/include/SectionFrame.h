#ifndef FOCAL_SECTION_FRAME_H
#define FOCAL_SECTION_FRAME_H

#include "focal_ui.h"

/* A tool rail beside a vertically scrolling column. A section has one rail
 * target and one or more rows. Each row has up to three stops side by side.
 * Stop and section IDs are nonzero and stable as sections are inserted or
 * removed. The caller owns the row content and its values.
 *
 * Focus is the toolkit's (focal_focus.h): the frame is a focus group (its
 * props' id) holding two, the rail's section targets and the column's
 * stops. Keys move between stops by where they lie; RIGHT and OK on the
 * rail enter the section at its entry stop, BACK on a stop returns to its
 * section on the rail, and the dial moves along the rail. A touch on a
 * stop, or on a control inside it, focuses it. Focal_focus(id, id) gives
 * the frame focus. */
enum Focal_SectionFrameDecoration {
    FOCAL_SECTION_DECORATIVE_FIRST = 1u,
    FOCAL_SECTION_DECORATIVE_SECOND = 2u,
    FOCAL_SECTION_DECORATIVE_THIRD = 4u,
};

#define FOCAL_SECTION_ROW_CELLS 3

struct Focal_SectionFrameRow {
    uint32_t cells[FOCAL_SECTION_ROW_CELLS];   /* content IDs left to right; zero ends the row */
    uint16_t height;
    uint16_t widths[FOCAL_SECTION_ROW_CELLS];  /* zero shares the remaining width evenly */
    uint8_t gap, decorative;
};

struct Focal_SectionFrameSection {
    uint32_t id, icon, entry;      /* entry is the stop selected from the rail */
    const struct Focal_SectionFrameRow *rows;
    uint8_t count, top, bottom, gap;
    uint8_t divider, changed;
};

struct Focal_SectionFrameDelegate {
    void (*draw)(void *context, uint32_t cell, int focused);
    /* Let the content handle a key before frame navigation. While on the
     * rail, stop is zero and only app-specific keys are offered. If handled,
     * the delegate can also name a stop to focus. */
    int (*input)(void *context, uint32_t stop, const struct Focal_Event *event,
                 uint32_t *next_stop);
    void (*leave)(void *context);
    /* Touches on individual cells; a touch on a stop focuses it. A tap the
     * delegate declines activates the stop. Decorative cells also receive
     * their touches but never take focus; a tap they decline, or one
     * between the cells, arrives with stop zero. */
    int (*gesture)(void *context, uint32_t stop, const struct Focal_Gesture *gesture);
    int (*hold)(void *context, uint32_t stop, const struct Focal_Gesture *gesture);
    /* Focus arrived at a stop, or at the rail (zero). */
    void (*focus_changed)(void *context, uint32_t stop);
};

struct Focal_SectionFrameProps {
    /* A new frame starts on the rail at initial_section when it is set,
     * otherwise at initial_stop. */
    uint32_t id, initial_stop, initial_section;
    /* Where focus goes when its stop or section is removed. */
    uint32_t fallback_stop, fallback_section;
    const struct Focal_SectionFrameSection *sections;
    uint16_t trailing_space;
    uint8_t count;
    /* Something the caller draws covers the column: its rows are hidden,
     * keeping their place. */
    uint8_t covered;
    const struct Focal_SectionFrameDelegate *delegate;
    void *context;
};

void Focal_SectionFrame(struct Focal_SectionFrameProps props);
/* Focus stop `stop` of the frame declared with id `frame`, once it is laid
 * out. Not during a pass. */
void Focal_SectionFrame_focus(uint32_t frame, uint32_t stop);
#define FOCAL_SECTION_FRAME(...) Focal_SectionFrame((struct Focal_SectionFrameProps){__VA_ARGS__})

#endif
