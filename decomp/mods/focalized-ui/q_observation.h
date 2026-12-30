/* What Q's app publishes of itself in guest RAM, for tools and walkthroughs.
 *
 * A reader looks at the page first and takes the rest as that page's. It can
 * read between any two of these writes, so the choices page is announced only
 * once its rows are there, and withdrawn before they go. */
#ifndef FOCALIZED_Q_OBSERVATION_H
#define FOCALIZED_Q_OBSERVATION_H
#include "q_assignment.h"
#include "q_menu.h"
#include "../lib/resources/qfn-stock/stock_actions.h"

#define Q_OBSERVED_CHOICES 64u

/* The published words; the build names each one for the readers. */
struct Focalized_QObservation {
    volatile enum Focalized_QPage *page;
    volatile unsigned int *focus, *choice, *tile, *choice_keys, *choice_count;
};

/* A host check replaces this to look at the words after every write. */
#ifndef Q_OBSERVATION_WRITE
#define Q_OBSERVATION_WRITE(word, value) ((word) = (value))
#endif

static inline void Focalized_QObservation_publish(const struct Focalized_QObservation *out,
                                                  const struct Focalized_QAssignment *assignment,
                                                  unsigned int focused)
{
    struct qfn_stock_action choices;
    unsigned int count = 0, index;
    const int choosing = assignment->page == FOCALIZED_Q_PAGE_CHOICES;
    if (!choosing) {
        Q_OBSERVATION_WRITE(*out->focus, assignment->page == FOCALIZED_Q_PAGE_ASSIGNMENT ?
                                             assignment->opening : focused);
        Q_OBSERVATION_WRITE(*out->page, assignment->page);
    } else if (Focalized_qSlotChoices(assignment->tile, &choices)) {
        count = assignment->choice_count < Q_OBSERVED_CHOICES ?
            assignment->choice_count : Q_OBSERVED_CHOICES;
    }
    for (index = 0; index < count; ++index)
        Q_OBSERVATION_WRITE(out->choice_keys[index], qfn_stock_key(&choices, index));
    Q_OBSERVATION_WRITE(*out->choice, assignment->choice_opening);
    Q_OBSERVATION_WRITE(*out->tile, assignment->tile);
    Q_OBSERVATION_WRITE(*out->choice_count, count);
    if (choosing) {
        Q_OBSERVATION_WRITE(*out->focus, focused);
        Q_OBSERVATION_WRITE(*out->page, assignment->page);
    }
}
#endif
