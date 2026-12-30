#undef NDEBUG
#include <assert.h>
#include "fm_film_groups.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

int main(void)
{
    const struct film_row rows[] = {
        {"ACROS", {20,21,22,23}, 4, {0x10,0x11,0x13,0x12,0x14}, 5, 0},
        {"MONOCHROME", {FM_FILM_MONOCHROME_IDS}, 4, {7,8,10,9,11}, 5, 0},
        {"CINESTILL", {214,203}, 2, {0x25,0x27}, 2, 1},
        {0, {24}, 1, {0x26}, 1, 1}
    };
    const struct film_row empty = {0};
    assert(FM_FilmGroups_findId(&empty, 1, 0) == -1);
    assert(FM_FilmGroups_filterCandidate(&empty, 1, 0, 1) == -1);
    assert(FM_FilmGroups_findId(rows, COUNT(rows), 23) == 0);
    assert(FM_FilmGroups_findId(rows, COUNT(rows), 24) == 3);
    assert(FM_FilmGroups_findId(rows, COUNT(rows), 0) == -1);
    assert(FM_FilmGroups_filterCandidate(rows, COUNT(rows), 0x10, 0x13) == -1);
    assert(FM_FilmGroups_filterCandidate(rows, COUNT(rows), 0x13, 0x10) == -1);
    assert(FM_FilmGroups_filterCandidate(rows, COUNT(rows), 0x13, 7) == 0);
    assert(FM_FilmGroups_filterCandidate(rows, COUNT(rows), 0xff, 7) == -1);
    return 0;
}
