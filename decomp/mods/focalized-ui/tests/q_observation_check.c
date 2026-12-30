/* A reader may look at Q's published words between any two of their writes:
 * whenever the page says choices, its tile and rows must be there. */
static void look(void);
#define Q_OBSERVATION_WRITE(word, value) do { (word) = (value); look(); } while (0)
#include "../q_observation.h"
#include <stdio.h>

enum { TILE = 3, CHOICES = 43 };

static volatile enum Focalized_QPage page;
static volatile unsigned int focus, choice, tile, keys[Q_OBSERVED_CHOICES], count;
static unsigned int looks, torn;

static void look(void)
{
    ++looks;
    if (page != FOCALIZED_Q_PAGE_CHOICES) return;
    if (tile != TILE || count != CHOICES || choice != 32u) { ++torn; return; }
    for (unsigned int i = 0; i < count; ++i)
        if (keys[i] != 100u + i) { ++torn; return; }
}

int Focalized_qSlotChoices(unsigned int slot, struct qfn_stock_action *out)
{
    (void)out;
    look();
    return slot == TILE;
}
unsigned int qfn_stock_key(const struct qfn_stock_action *action, unsigned int index)
{
    (void)action;
    return 100u + index;
}

int main(void)
{
    const struct Focalized_QObservation words = {&page, &focus, &choice, &tile, keys, &count};
    struct Focalized_QAssignment q = {.page = FOCALIZED_Q_PAGE_ASSIGNMENT, .opening = TILE};
    Focalized_QObservation_publish(&words, &q, 7);
    int ok = page == FOCALIZED_Q_PAGE_ASSIGNMENT && focus == TILE && count == 0;
    q.page = FOCALIZED_Q_PAGE_CHOICES;
    q.tile = TILE;
    q.choice_count = CHOICES;
    q.choice_opening = 32;
    Focalized_QObservation_publish(&words, &q, 7);
    ok &= page == FOCALIZED_Q_PAGE_CHOICES && count == CHOICES;
    /* The same page again, then back to the tiles. */
    Focalized_QObservation_publish(&words, &q, 7);
    q.page = FOCALIZED_Q_PAGE_ASSIGNMENT;
    q.tile = 0;
    q.choice_count = 0;
    Focalized_QObservation_publish(&words, &q, 7);
    ok &= page == FOCALIZED_Q_PAGE_ASSIGNMENT && count == 0;
    q.page = FOCALIZED_Q_PAGE_ROOT;
    Focalized_QObservation_publish(&words, &q, 7);
    ok &= page == FOCALIZED_Q_PAGE_ROOT && focus == 7;
    printf("%u reads, %u torn\n", looks, torn);
    return !(ok && looks && !torn);
}
