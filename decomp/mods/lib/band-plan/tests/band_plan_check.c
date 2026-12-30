#include <stdio.h>

#include "fm_band_plan.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

int main(void)
{
    unsigned char plane[4096] __attribute__((aligned(32)));
    /* 32-byte rows: every line holds one row. */
    CHECK(FM_band_one_row_a_line(plane, 32, 32, 8));
    /* 48-byte rows: a line holds the end of one row and the start of the next. */
    CHECK(!FM_band_one_row_a_line(plane, 48, 48, 8));
    /* 64-byte rows on a 32-byte boundary hold one row per two lines. */
    CHECK(FM_band_one_row_a_line(plane, 64, 64, 8));
    CHECK(!FM_band_one_row_a_line(plane + 1, 64, 64, 8));
    CHECK(FM_band_one_row_a_line(plane, 64, 64, 1));
    CHECK(!FM_band_one_row_a_line(plane, 32, 40, 8));
    CHECK(FM_band_choose_in_place(plane, 32, 32, 8, 0, 0));
    CHECK(!FM_band_choose_in_place(plane, 48, 48, 8, 0, 0));
    CHECK(FM_band_choose_in_place(plane, 32, 32, 8, 0, 2));
    CHECK(!FM_band_choose_in_place(plane, 32, 32, 8, 2, 2));
    CHECK(FM_band_choose_in_place(plane, 32, 32, 8, 4, 2));
    puts("ok");
    return 0;
}
