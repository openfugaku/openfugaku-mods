/* The table format check shared by every body (fm_film_table_slots.h). */
#include <stdint.h>
#include "include/fm_film_table_slots.h"

int FM_FilmTableSlot_valid(const void *table, uint32_t bytes)
{
    const uint16_t *node = table;
    uint32_t r, g, b;
    if (!table || bytes != FM_FILM_TABLE_BYTES) return 0;
    for (b = 0; b < FM_FILM_TABLE_NODES_PER_AXIS; b++)
        for (g = 0; g < FM_FILM_TABLE_NODES_PER_AXIS; g++)
            for (r = 0; r < FM_FILM_TABLE_NODES_PER_AXIS; r++, node += 4) {
                int used = r < FM_FILM_TABLE_USED_NODES && g < FM_FILM_TABLE_USED_NODES &&
                           b < FM_FILM_TABLE_USED_NODES;
                if (node[3]) return 0;
                if (used ? (node[0] > FM_FILM_TABLE_MAX || node[1] > FM_FILM_TABLE_MAX ||
                            node[2] > FM_FILM_TABLE_MAX)
                         : (node[0] | node[1] | node[2]))
                    return 0;
            }
    return 1;
}
