#include <assert.h>
#include <string.h>
#include "fm_film_edit.h"

int main(void)
{
    struct film_recipe r = {.matrix = {1000, 20, 4, 0, 1024, 0, 8, -8, 1024}, .chroma = {1000, 0, 0, 1000}}, other = {0};
    int i, row;
    for (i = 0; i < 28; ++i) r.points[i] = (unsigned short)(i * 600);

    /* White lock: every row keeps its sum. */
    static const int cells[][2] = {{1, 40}, {4, -24}, {8, 17}, {6, -8}};
    for (i = 0; i < 4; ++i) FM_FilmEdit_matrixCell(&r, cells[i][0], cells[i][1]);
    for (row = 0; row < 3; ++row)
        assert(r.matrix[3 * row] + r.matrix[3 * row + 1] + r.matrix[3 * row + 2] == 1024);
    assert(r.matrix[1] == 60);

    /* A handle takes its two neighbors along, inside the curve's range. */
    FM_FilmEdit_moveHandle(&r, 3, 200);
    assert(r.points[7] == 4200 && r.points[8] == 5000 && r.points[9] == 5600 && r.points[10] == 6200 && r.points[11] == 6600);
    FM_FilmEdit_moveHandle(&r, 9, 5000);
    assert(r.points[27] == 16383);

    FM_FilmEdit_saturation(&r, 10);
    assert(r.chroma[0] == 1100 && r.chroma[3] == 1100);
    FM_FilmEdit_rotate(&r, 5);                              /* 1100 cos and sin 5 degrees, rounded down */
    assert(r.chroma[0] == 1095 && r.chroma[1] == -96 && r.chroma[2] == 95 && r.chroma[3] == 1095);

    /* An edge pushes the ones it passes. */
    FM_FilmEdit_luma(&r, 11, 5);
    assert(r.bounds[0] == 0 && r.bounds[1] == 10 && r.bounds[2] == 10 && r.bounds[3] == 10);

    for (i = 0; i < FM_FILM_GROUPS; ++i) {
        assert(!FM_FilmEdit_sameGroup(&r, &other, i));
        FM_FilmEdit_copyGroup(&other, &r, i);
        assert(FM_FilmEdit_sameGroup(&r, &other, i));
    }
    assert(!memcmp(&r, &other, sizeof r));
    return 0;
}
