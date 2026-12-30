/* Host C equivalent of row.S (for tools.ctest unit tests on the host CPU). */
#include "x70_color_chrome.h"

void x70_chrome_row(unsigned int *pairs, unsigned int count, const unsigned int *map, const unsigned int *gates)
{
    unsigned int p;
    for (p = 0; p < count; ++p) {
        unsigned int v = pairs[p];
        unsigned int cb = (v >> 16) & 0xffu, cr = (v >> 24) & 0xffu;
        unsigned int w = map[(cr >> 1) << 7 | cb >> 1];
        unsigned int e = w >> 16, m = w & 0xffu;
        unsigned int dc, db, y0, y1, g0, g1, d0, d1;
        int at0, at1, ny0, ny1;
        if (!e)
            continue;
        dc = e & 0xffu;
        db = e >> 8;
        y0 = v & 0xffu;
        y1 = (v >> 8) & 0xffu;
        at0 = (int)y0 - (int)m;
        at1 = (int)y1 - (int)m;
        g0 = gates[at0 < 0 ? 0 : at0];
        g1 = gates[at1 < 0 ? 0 : at1];
        d0 = (dc * (g0 & 0xffffu) + db * (g0 >> 16) + 128u) >> 8;
        d1 = (dc * (g1 & 0xffffu) + db * (g1 >> 16) + 128u) >> 8;
        ny0 = (int)y0 - (int)d0;
        ny1 = (int)y1 - (int)d1;
        pairs[p] = (unsigned int)(ny0 < 0 ? 0 : ny0) |
                   ((unsigned int)(ny1 < 0 ? 0 : ny1) << 8) |
                   (v & 0xffff0000u);
    }
}

void x70_chrome_row_dense(unsigned int *pairs, unsigned int count, const unsigned int *map, const unsigned int *gates)
{
    x70_chrome_row(pairs, count, map, gates);
}
