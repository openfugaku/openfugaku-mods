#include "fm_focus_positions.h"

/* a / b, rounded; b < 2^63 */
static unsigned long long divide(unsigned long long a, unsigned long long b)
{
    unsigned long long rest = 0, out = 0;
    unsigned int i;
    a += b >> 1;
    for (i = 0; i < 64; i++) {
        rest = rest << 1 | a >> 63;
        a <<= 1;
        out <<= 1;
        if (rest >= b) {
            rest -= b;
            out |= 1;
        }
    }
    return out;
}

unsigned int FM_FocusTable_valid(const struct fm_focus_table *table)
{
    unsigned int i;
    if (table->mm[0] == 0 || table->units[0] <= table->units[table->last])
        return 0;
    for (i = 1; i <= table->last; i++)
        if (table->units[i] > table->units[i - 1] || table->mm[i] < table->mm[i - 1])
            return 0;
    return 1;
}

/* Between the points a and b at da and db mm: 1 / (1/da + (1/db - 1/da) * m / n), m = a - position, n = a - b. The numbers
 * stay below 2^60 */
unsigned int FM_FocusTable_distance(const struct fm_focus_table *table, int position)
{
    unsigned int i, da, db, m, n;
    if (position > table->units[0])
        position = table->units[0];
    if (position <= table->units[table->last])
        return 0;
    for (i = 1; i < table->last && table->units[i] >= position; i++)
        ;
    da = table->mm[i - 1];
    db = table->mm[i];
    m = (unsigned int)(table->units[i - 1] - position);
    n = (unsigned int)(table->units[i - 1] - table->units[i]);
    return (unsigned int)divide((unsigned long long)da * db * n * 1000,
                                (unsigned long long)db * (n - m) + (unsigned long long)da * m);
}

int FM_FocusTable_position(const struct fm_focus_table *table, unsigned int um, unsigned int *there)
{
    unsigned int i, da, db, n;
    *there = 0;
    if (um < table->mm[0] * 1000u)
        return table->units[0];
    for (i = 1; i <= table->last && um >= table->mm[i] * 1000u; i++)
        ;
    if (i > table->last)
        return table->units[table->last];
    *there = 1;
    da = table->mm[i - 1];
    db = table->mm[i];
    n = (unsigned int)(table->units[i - 1] - table->units[i]);
    return table->units[i - 1] - (int)divide((unsigned long long)n * db * (um - da * 1000),
                                             (unsigned long long)um * (db - da));
}
