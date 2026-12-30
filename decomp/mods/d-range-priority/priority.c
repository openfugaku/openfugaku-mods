#include "priority.h"
static const int dr[] = {0, 0, 2, 3}; /* AUTO, AUTO, DR200, DR400 */
int priority_allowed(const struct priority_stock *stock, int mode)
{
    return mode >= 0 && mode < PRIORITY_COUNT &&
        (mode == PRIORITY_OFF || stock->available(FM_TONE_RANGE_DYNAMIC_RANGE, dr[mode]));
}
static void apply(const struct priority_stock *stock, unsigned int id, int value)
{
    if (stock->read(id) != value) stock->apply(id, value);
}
void priority_enforce(const struct priority_state *state, const struct priority_stock *stock)
{
    if (!state->mode) return;
    /* ISO/mode transitions remain stock-owned. Never force an unavailable DR.
     * A later eligible transition reapplies the remembered priority choice. */
    if (priority_allowed(stock, state->mode)) apply(stock, FM_TONE_RANGE_DYNAMIC_RANGE, dr[state->mode]);
    apply(stock, FM_TONE_RANGE_HIGHLIGHT, stock->soft_tone);
    apply(stock, FM_TONE_RANGE_SHADOW, stock->soft_tone);
}
int priority_select(struct priority_state *state, const struct priority_stock *stock, int mode)
{
    int i;
    if (!priority_allowed(stock, mode)) return 0;
    if (mode == state->mode) return 0;
    if (!state->mode)
        for (i = 0; i < FM_TONE_RANGE_COUNT; ++i) state->saved[i] = stock->read((unsigned int)i);
    state->mode = mode;
    if (mode) priority_enforce(state, stock);
    else for (i = 0; i < FM_TONE_RANGE_COUNT; ++i) apply(stock, (unsigned int)i, state->saved[i]);
    return 1;
}
