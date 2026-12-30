#ifndef FOCALIZED_Q_ASSIGNMENT_H
#define FOCALIZED_Q_ASSIGNMENT_H

#include "OptionList.h"
#include "menu_model.h"

/* Q's assignment page (EDIT/SAVE QUICK MENU inside Q): the tiles' current
 * functions, and on OK one tile's choices. The Q app pushes it on a long Q
 * press and pops it with BACK or Q; lib/resources qfn's assignment
 * transaction (x70_qfn_q_edit_begin/end) spans it while stock's Q stays live
 * underneath. Its slots come from the body's Q adapter (Focalized_qSlot). */
enum Focalized_QPage {
    FOCALIZED_Q_PAGE_ROOT,       /* Q's tiles over live view */
    FOCALIZED_Q_PAGE_ASSIGNMENT, /* the assignment tiles */
    FOCALIZED_Q_PAGE_CHOICES,    /* a tile's choices over the assignment tiles */
};

struct Focalized_QAssignment {
    const struct Focalized_MenuModel *model;
    enum Focalized_QPage page;
    /* The tile the page opens at, and the tile whose choices are open. */
    unsigned int opening, tile;
    struct Focalized_MenuItem slot;
    unsigned int choice_count, choice_opening;
    struct Focal_Row title, scratch;
    struct Focal_Row option_title;
};

struct Focalized_QAssignmentProps {
    struct Focalized_QAssignment *page;
};

/* Pushes the page at Q's focused tile; 0 when stock's function lock or the
 * qfn transaction refuses. */
int Focalized_QAssignment_push(struct Focalized_QAssignment *page, unsigned int tile);
/* Pops the page (and its choices) back to Q's tiles. */
void Focalized_QAssignment_pop(struct Focalized_QAssignment *page);
/* Declares the page while it is pushed (the Q app's layout pass). */
void Focalized_QAssignment(struct Focalized_QAssignmentProps props);
#define FOCALIZED_Q_ASSIGNMENT(...) \
    Focalized_QAssignment((struct Focalized_QAssignmentProps){__VA_ARGS__})
/* A key the page's components left: BACK pops; every other key stays on
 * the page, away from stock's Q underneath. */
int Focalized_QAssignment_respond(struct Focalized_QAssignment *page, const struct Focal_Event *event);

#endif
