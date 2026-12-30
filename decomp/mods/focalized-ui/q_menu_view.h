/* Q's page as both bodies draw it: the title bar, sixteen tiles over the
 * screen, the focused tile's value strip and chevrons, and the footer hints.
 * The data comes from the body's own Q (focal_q_menu.h); the caller owns Q's
 * session, its keys and when the page is up. */
#ifndef FOCALIZED_Q_MENU_VIEW_H
#define FOCALIZED_Q_MENU_VIEW_H

#include "focal_q_menu.h"

void Focalized_QView(const struct Focalized_QContent *content);
/* Lays out a set of `count` tiles in `columns` (0: the grid's) about `middle`, layout units below the title. */
struct Focal_Grid;
void Focalized_QPlaceSet(struct Focal_Grid *grid, unsigned int count, unsigned int columns, unsigned int middle);
/* Static tiles show the current artwork directly; a strip scrolls to a dial
 * step's value and follows a finger. */
enum Focalized_QStripMode {
    FOCALIZED_Q_STATIC,
    FOCALIZED_Q_STRIP,
    /* No strip: static tiles, and a finger's swipe steps the value as the dial does. */
    FOCALIZED_Q_STEPS,
};

void Focalized_QViewSample(const struct Focalized_QContent *content,
                            enum Focalized_QStripMode mode);
/* 1 while the strip is still stepping stock toward its value. */
int Focalized_QViewDriving(void);
/* Q closed: forget the strip and the prepared titles. */
void Focalized_QViewReset(void);
/* Focalized_QView and Focalized_QViewSample as hot code calls them (the
 * X-T20 keeps the page in cold text, entered only through these). */
extern void (*const Focalized_QViewDrawPage)(const struct Focalized_QContent *content);
extern void (*const Focalized_QViewSamplePage)(const struct Focalized_QContent *content,
                                                enum Focalized_QStripMode mode);

#endif
