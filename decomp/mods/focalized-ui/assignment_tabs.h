/* What an Fn button or a Q menu slot can hold, sorted into tabs.
 *
 * A body's choice list is one long list. With a place for each choice
 * (Focalized_assignmentPlace) the sheet shows it as tabs grouped like the
 * menu, with headings for the settings that belong together, and a first tab
 * with what the buttons hold now. The choices stay the body's: this only
 * orders them, and names a row's choice by its index in the body's list.
 *
 * One sheet is open at a time, so there is one of these. */
#ifndef FOCALIZED_ASSIGNMENT_TABS_H
#define FOCALIZED_ASSIGNMENT_TABS_H

#include "focal_components.h"
#include <stdint.h>

enum Focalized_AssignmentTab {
    FOCALIZED_ASSIGNMENT_IN_USE,
    FOCALIZED_ASSIGNMENT_IMAGE,
    FOCALIZED_ASSIGNMENT_FOCUS,
    FOCALIZED_ASSIGNMENT_SHOOTING,
    FOCALIZED_ASSIGNMENT_FLASH,
    FOCALIZED_ASSIGNMENT_MOVIE,
    FOCALIZED_ASSIGNMENT_SETUP,
    FOCALIZED_ASSIGNMENT_TABS,
};

enum { FOCALIZED_ASSIGNMENT_SLOTS = 16, FOCALIZED_ASSIGNMENT_BAND = 48 };

struct Focalized_AssignmentPlace {
    const char *heading;    /* the group the choice stands in, or 0 */
    unsigned char tab;
    unsigned char none;     /* the choice that empties a slot */
    unsigned char mod;      /* not one of stock's own functions */
};

/* The body's knowledge: where the choice `key` of the Fn list, or of the Q
 * list, belongs, and each tab's pictogram. A body without them keeps its
 * plain list. */
int Focalized_assignmentPlace(int quick, uint32_t key,
                              struct Focalized_AssignmentPlace *out) __attribute__((weak));
unsigned int Focalized_assignmentTabGlyph(unsigned int tab) __attribute__((weak));

struct Focalized_AssignmentSource {
    uint32_t (*key)(const void *context, unsigned int choice);
    int (*row)(const void *context, unsigned int choice, struct Focal_Row *out);
    int (*allowed)(const void *context, unsigned int choice);
    void (*slot_name)(const void *context, unsigned int slot, struct Focal_Text *out);
    uint32_t (*revision)(const void *context);  /* what the choices were read at, or 0 */
    const void *context;
    unsigned char swaps;    /* the body can swap two slots */
};

/* Opens the sheet for `target`: `held` is the choice key each slot holds.
 * 0 when the body has no places, or the list does not fit: the caller shows
 * its plain list. */
int Focalized_assignmentOpen(int quick, const struct Focalized_AssignmentSource *source,
                             unsigned int choices, const uint32_t *held,
                             unsigned int slots, unsigned int target);
void Focalized_assignmentClose(void);
int Focalized_assignmentOpened(void);

unsigned int Focalized_assignmentTab(void);
const char *Focalized_assignmentTabName(void);
unsigned int Focalized_assignmentCount(void);
/* The row in focus, and a serial that changes with every request to move it. */
unsigned int Focalized_assignmentFocus(void);
uint32_t Focalized_assignmentSerial(void);
uint32_t Focalized_assignmentRevision(void);
/* The row of what the slot holds now, or -1 on the tabs without it. */
int Focalized_assignmentCurrent(void);

int Focalized_assignmentRow(unsigned int row, struct Focal_Row *out);
int Focalized_assignmentAllowed(unsigned int row);
/* The choice, or the other slot, that OK takes on a row: 1 a choice, 2 a slot
 * to swap with, 0 nothing. */
enum { FOCALIZED_ASSIGNMENT_CHOICE = 1, FOCALIZED_ASSIGNMENT_SWAP = 2 };
unsigned int Focalized_assignmentPick(unsigned int row, unsigned int *index);
/* The choice shown for a row, also for a slot's: the function that slot holds. -1: none. */
int Focalized_assignmentShown(unsigned int row);

/* The list moved the focus itself (a tap, a scroll). */
void Focalized_assignmentFocused(unsigned int row);
void Focalized_assignmentStep(int direction);
void Focalized_assignmentTurn(int direction);
void Focalized_assignmentShow(unsigned int tab);
/* The slot took `choice`: it leads RECENT the next time. */
void Focalized_assignmentTook(unsigned int choice);

/* The choice that carries `key`, or -1. */
int Focalized_assignmentChoiceOf(uint32_t key);
/* OK on the row in focus would swap two slots. */
int Focalized_assignmentSwapping(void);
/* The open sheet as Q's assignment page shows it, over the slots. */
struct Focalized_QAssignmentChoices;
void Focalized_assignmentChoices(struct Focalized_QAssignmentChoices *out);

/* The open sheet's rows, for the list that shows them. */
extern const struct Focal_OptionListSource Focalized_assignmentRows;

/* The sheet as a list of its own over a page. The opener says what a choice does. */
struct Focalized_AssignmentSheet {
    uint32_t id, underneath;
    const struct Focal_Text *name;                  /* the slot's, beside the tab's */
    const struct Focal_OptionListDelegate *delegate;
    void *context;
    unsigned char presented;
};
void Focalized_assignmentSheet(const struct Focalized_AssignmentSheet *view);

/* The tab strip (Focal_OptionListProps.band): a tap on a tab shows it. */
void Focalized_assignmentBand(void *context);
/* The sheet's three footer hints; OK swaps on another slot's row. */
const struct Focal_FooterHint *Focalized_assignmentHints(int swapping);

#endif
