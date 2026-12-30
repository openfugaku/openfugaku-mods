/* The rows of row.S in plain C on a raster of any byte order. */
#include "x70_color_chrome.h"

static void row(unsigned char *at, unsigned int pairs, const struct x70_chrome_tables *t,
                const struct x70_chrome_order *order)
{
    unsigned int p, k;
    for (p = 0; p < pairs; ++p, at += 4) {
        unsigned int w = t->map[(at[order->cr] >> 1) << 7 | at[order->cb] >> 1], e = w >> 16;
        unsigned int dc = e & 0xffu, db = (e >> 8) & 0xffu;
        int m = (int)(w & 0xffu);
        if (!e)
            continue;
        for (k = 0; k < 2; ++k) {
            unsigned char *y = &at[k ? order->y1 : order->y0];
            unsigned int g = t->gates[(int)*y < m ? 0 : (int)*y - m];
            int value = (int)*y - (int)((dc * (g & 0xffffu) + db * (g >> 16) + 128) >> 8);
            *y = (unsigned char)(value < 0 ? 0 : value);
        }
    }
}

int x70_chrome_rows_in_order(const struct x70_chrome_tables *t, unsigned char *rows, unsigned int pairs,
                             unsigned int count, unsigned int stride, const struct x70_chrome_order *order)
{
    unsigned int y;
    if (order->y0 == 0 && order->y1 == 1 && order->cb == 2 && order->cr == 3)
        return x70_chrome_rows(t, rows, pairs, count, stride);
    if (!t->ready || pairs * 4 > stride)
        return -22;
    for (y = 0; y < count; ++y)
        row(rows + y * stride, pairs, t, order);
    return 0;
}
