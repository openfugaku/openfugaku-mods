/* FM_FilmTableSlot_valid: the identity table passes; a value past 12 bits,
 * a nonzero pad, a nonzero unused node and a wrong length are refused. */
#include "fm_film_table_slots.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t table[FM_FILM_TABLE_BYTES / 2];

static uint16_t *node(unsigned int r, unsigned int g, unsigned int b)
{
    return table + 4u * (r + FM_FILM_TABLE_NODES_PER_AXIS * (g + FM_FILM_TABLE_NODES_PER_AXIS * b));
}

static void identity(void)
{
    memset(table, 0, sizeof table);
    for (unsigned int b = 0; b < FM_FILM_TABLE_USED_NODES; b++)
        for (unsigned int g = 0; g < FM_FILM_TABLE_USED_NODES; g++)
            for (unsigned int r = 0; r < FM_FILM_TABLE_USED_NODES; r++) {
                uint16_t *n = node(r, g, b);
                n[0] = (uint16_t)(r * 256u > FM_FILM_TABLE_MAX ? FM_FILM_TABLE_MAX : r * 256u);
                n[1] = (uint16_t)(g * 256u > FM_FILM_TABLE_MAX ? FM_FILM_TABLE_MAX : g * 256u);
                n[2] = (uint16_t)(b * 256u > FM_FILM_TABLE_MAX ? FM_FILM_TABLE_MAX : b * 256u);
            }
}

int main(void)
{
    assert(FM_FILM_TABLE_BYTES == 0xb640u);
    identity();
    assert(FM_FilmTableSlot_valid(table, FM_FILM_TABLE_BYTES));
    assert(!FM_FilmTableSlot_valid(table, FM_FILM_TABLE_BYTES - 8u));
    assert(!FM_FilmTableSlot_valid(0, FM_FILM_TABLE_BYTES));
    node(3, 4, 5)[1] = FM_FILM_TABLE_MAX + 1u;
    assert(!FM_FilmTableSlot_valid(table, FM_FILM_TABLE_BYTES));
    identity();
    node(0, 0, 0)[3] = 1;
    assert(!FM_FilmTableSlot_valid(table, FM_FILM_TABLE_BYTES));
    identity();
    node(17, 2, 2)[0] = 1;
    assert(!FM_FilmTableSlot_valid(table, FM_FILM_TABLE_BYTES));
    puts("film table slots: table format check passed");
    return 0;
}
