/* Host driver for values.c: prints one line per query for test_values.py. */
#include <stdio.h>
#include "tone_curve.h"

int main(void)
{
    struct tone_curve_scale scale;
    char text[16];
    int v, i;
    for (i = -1; i <= 5; i++) printf("from_index %d %d\n", i, tone_curve_value_from_index(i));
    for (v = -5; v <= 9; v++) printf("to_index %d %d\n", v, tone_curve_index_from_value(v));
    for (v = -4; v <= 8; v++) printf("step %d %d %d %d\n", v, tone_curve_step(v, 1, 4), tone_curve_step(v, -1, 4), tone_curve_step(v, 1, 8));
    for (v = -5; v <= 9; v++) { tone_curve_format(text, v); printf("format %d %s\n", v, text); }
    tone_curve_row_value(text, 2, -2); printf("row %s\n", text);
    tone_curve_row_value(text, 0, 4); printf("row %s\n", text);
    tone_curve_row_value(text, -4, 0); printf("row %s\n", text);
    tone_curve_scale(&scale, 100, 4);
    for (v = -4; v <= 4; v++) printf("tick %d %d\n", v, tone_curve_tick_y(&scale, v));
    tone_curve_scale(&scale, 100, 8);
    for (v = -4; v <= 8; v++) printf("tick8 %d %d\n", v, tone_curve_tick_y(&scale, v));
    printf("columns %d %d\n", tone_curve_column_centre(0), tone_curve_column_centre(1));
    return 0;
}
