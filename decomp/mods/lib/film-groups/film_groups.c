#include "fm_film_groups.h"

static int contains(const unsigned char *values, unsigned int count, unsigned int value)
{
    while (count)
        if (values[--count] == value) return 1;
    return 0;
}

int FM_FilmGroups_findId(const struct film_row *rows, unsigned int count, unsigned int id)
{
    unsigned int i;
    for (i = 0; i < count; ++i)
        if (contains(rows[i].ids, rows[i].id_count, id)) return (int)i;
    return -1;
}

int FM_FilmGroups_filterCandidate(const struct film_row *rows, unsigned int count,
                                unsigned int key, unsigned int current)
{
    unsigned int i;
    for (i = 0; i < count; ++i)
        if (contains(rows[i].keys, rows[i].key_count, key))
            return contains(rows[i].keys, rows[i].key_count, current) ? -1 : (int)i;
    return -1;
}
