/* stdin: lines "count tolerance need p0 p1 ..."; stdout: "found mean" per line. */
#include <stdio.h>
#include "af_math.h"
enum { POINTS = 50 };
int main(void)
{
    int count, tolerance, need, i, v, mean;
    while (scanf("%d %d %d", &count, &tolerance, &need) == 3) {
        short p[POINTS];
        for (i = 0; i < count; ++i) {
            if (scanf("%d", &v) != 1) return 1;
            if (i < POINTS) p[i] = (short)v;
        }
        mean = 0;
        i = af_math_zone_group(p, count, tolerance, need, &mean);
        printf("%d %d\n", i, mean);
    }
    return 0;
}
