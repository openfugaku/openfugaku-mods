/* Q's assignment page (EDIT/SAVE QUICK MENU) as both bodies draw it: the
 * title bar, the sixteen slot tiles with the function each slot holds, the
 * sheet of one slot's choices and the footer hints.
 *
 * The data is the body's (q_assignment.h): what each slot shows, which slot
 * has the focus, the open slot's choices. The caller owns the session around
 * the page: its keys, its assignment transaction, and when the page is up. */
#ifndef FOCALIZED_Q_ASSIGNMENT_VIEW_H
#define FOCALIZED_Q_ASSIGNMENT_VIEW_H

#include "OptionList.h"
#include "Grid.h"
#include "focal_footer.h"
#include "focal_list_page.h"
#include "focal_q_menu.h"

/* One of the sixteen slots. */
struct Focalized_QAssignmentSlot {
    /* The slot's badge, which the grid draws centered at its icon size: the
     * X70 resolves its function's icon to one. 0 when the slot has none. */
    unsigned int artwork;
    /* A badge the body measures itself (stock's canvases are mostly empty
     * plate), which the page draws trimmed to its ink. */
    const struct Focalized_QArtwork *art;
    /* The slot's text, for a slot with no badge it can draw. */
    const char *caption;
    unsigned char enabled;
};

/* The sheet over the slots: one slot's choices. */
struct Focalized_QAssignmentChoices {
    struct Focal_Row title;
    struct Focal_FooterHint hints[3];
    /* The rows; without a `current`, `current` below is the slot's own choice. */
    struct Focal_OptionListSource rows;
    const void *rows_context;
    /* A strip between the title and the rows, such as tabs, and the page of
     * rows it shows (OptionList.h). */
    void (*band)(void *context);
    unsigned short band_height, page;
    /* The slot the sheet belongs to. */
    unsigned int tile;
    unsigned int count, hint_count;
    int current; /* the slot's own choice, or -1 */
    unsigned int focused;
    uint32_t serial;
    unsigned char presented;
};

/* What the page asks its body to do. The grid's callbacks run only when the
 * page owns the input (`owns_input`); a body that keeps stock's keys is
 * given `slot_tapped` and nothing else. */
struct Focalized_QAssignmentViewDelegate {
    void (*slot_focused)(void *context, unsigned int index);
    void (*slot_selected)(void *context, unsigned int index);
    void (*back)(void *context);
    void (*slot_tapped)(void *context, unsigned int index);
    void (*choice_focused)(void *context, unsigned int index);
    void (*choice_chosen)(void *context, unsigned int index);
    void (*choice_dismissed)(void *context);
    void (*choice_rows)(void *context, const struct Focal_LazyRows *rows);
    void (*choice_moved_out)(void *context);
};

struct Focalized_QAssignmentView {
    Clay_ElementId page;
    const struct Focal_Grid *grid;
    struct Focal_Row title;
    struct Focal_FooterHint hints[2];
    struct Focalized_QAssignmentSlot slots[16];
    unsigned int count; /* how many of them the page has; 0 for all sixteen */
    struct Focalized_QAssignmentChoices choices;
    const struct Focalized_QAssignmentViewDelegate *delegate;
    void *context;
    unsigned int focused;
    /* The page's own footer hints (the slots' page); 0 for a body that
     * shows none. */
    unsigned int hint_count;
    /* 1: the page takes the grid's keys (the X70's Focal page); 0: the
     * body's own keys move the grid's focus and the page only follows
     * (the X-T20, whose stock keeps every key). */
    unsigned char owns_input;
    /* 1: the page draws each slot's `art` and `caption` itself, because the
     * body's stock artwork needs measuring (the X-T20); 0: the grid draws
     * the slot's `artwork` (the X70). */
    unsigned char draws_slots;
    /* 1: the focused slot draws the theme's focus stripe under its badge. */
    unsigned char stripe;
    /* 1: the page paints the theme's background; 0 leaves what is beneath
     * it visible (the X-T20 over its live view). */
    unsigned char paints_background;
};

/* The slots' page's hints, and those of a plain choice sheet. */
extern const struct Focal_FooterHint Focalized_QAssignmentSlotHints[2], Focalized_QAssignmentChoiceHints[2];

void Focalized_QAssignmentViewDeclare(const struct Focalized_QAssignmentView *view);
/* XPP uses this entry when the stock Q assignment screen is active. */
extern void (*const Focalized_QAssignmentDrawPage)(const struct Focalized_QAssignmentView *view);

#endif
