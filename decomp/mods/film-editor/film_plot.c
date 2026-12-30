#include "film_sims.h"
#include "film_plot.h"

/* Inclusive corners, as rect(); the canvas takes half-open sizes. */
static void fill(const struct FM_FilmPlot *c, int x0, int y0, int x1, int y1,
                 enum FM_FilmPlotRole role, int alpha)
{
    if (x1 < x0) { int t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { int t = y0; y0 = y1; y1 = t; }
    c->fill(c->context, x0, y0, x1 - x0 + 1, y1 - y0 + 1, role, (unsigned int)alpha);
}

/* Tone curve: segments drawn equal width (their inputs double each time, so
 * this is a stops axis), output upward; Bezier per segment. A thumbnail
 * samples each segment 3 times with small dots to stay inside the shared
 * 80-rectangle budget of the four home thumbnails. */
static void curve_dots(const struct FM_FilmPlot *c, const struct film_recipe *r, int step, int dot, int alpha)
{
    int w = c->width, h = c->height, seg, k;
    for (seg = 0; seg < 9; seg++) {
        const unsigned short *p = r->points + 3 * seg;
        for (k = seg ? step : 0; k <= 6; k += step) {
            int t = k * 1024 / 6, u = 1024 - t;
            int v = (int)(((long long)u*u*u*p[0] + 3LL*u*u*t*p[1] + 3LL*u*t*t*p[2] + (long long)t*t*t*p[3]) >> 30);
            int px = (seg * 6 + k) * (w - 3) / 54, py = h - 3 - v * (h - 5) / 16383;
            fill(c, px, py, px + dot, py + dot, FM_FILM_PLOT_INK, alpha);
        }
    }
}

/* The panel frames the plot (dim box) and draws the saved curve dim under
 * the working one: 4 + 19 + 55 + 1 rectangles, inside the 80 budget. */
void FM_FilmPlot_curve(const struct FM_FilmPlot *c, const struct film_recipe *r,
                       const struct film_recipe *saved, int handle, int thumb)
{
    int w = c->width, h = c->height;
    if (thumb) {
        fill(c, 0, h - 2, w, h - 1, FM_FILM_PLOT_INK, 128);
        curve_dots(c, r, 3, 1, 255);
    } else {
        fill(c, 0, 0, w - 1, 0, FM_FILM_PLOT_INK, 90);
        fill(c, 0, h - 1, w - 1, h - 1, FM_FILM_PLOT_INK, 200);
        fill(c, 0, 0, 0, h - 1, FM_FILM_PLOT_INK, 90);
        fill(c, w - 1, 0, w - 1, h - 1, FM_FILM_PLOT_INK, 90);
        curve_dots(c, saved, 3, 1, 110);
        curve_dots(c, r, 1, 2, 255);
    }
    if (handle >= 0) {
        int px = handle * 6 * (w - 3) / 54, py = h - 3 - r->points[3 * handle] * (h - 5) / 16383;
        fill(c, px - 4, py - 4, px + 5, py + 5, FM_FILM_PLOT_ACCENT, 255);
    }
}

/* Matrix: where six saturated hues land, in a chroma plane. The built-in
 * films put them up to 1.70x the unit radius (out/gen/film-provenance.json),
 * so a unit is 4/7 of the half-slot and every point stays inside the slot. */
void FM_FilmPlot_matrix(const struct FM_FilmPlot *c, const struct film_recipe *r, int thumb)
{
    static const signed char hues[6][3] = {{1,0,0},{1,1,0},{0,1,0},{0,1,1},{0,0,1},{1,0,1}};
    int cx = c->width / 2, cy = c->height / 2, scale = (c->height / 2 - 4) * 4 / 7, i;
    int dot = thumb ? 2 : 3;
    if (!thumb) {                        /* axes through neutral */
        fill(c, 0, cy, c->width - 1, cy, FM_FILM_PLOT_INK, 70);
        fill(c, cx, 0, cx, c->height - 1, FM_FILM_PLOT_INK, 70);
    }
    fill(c, cx - dot, cy - dot, cx + dot, cy + dot, FM_FILM_PLOT_ACCENT, 255);   /* white point */
    for (i = 0; i < 6; i++) {
        int o[3], k, a, b, px, py;
        for (k = 0; k < 3; k++)
            o[k] = r->matrix[3*k] * hues[i][0] + r->matrix[3*k+1] * hues[i][1] + r->matrix[3*k+2] * hues[i][2];
        a = o[0] - (o[1] + o[2]) / 2;           /* Q10 */
        b = (o[1] - o[2]) * 887 / 1024;
        px = cx + a * scale / 1024;            /* pure white maps to the centre */
        py = cy - b * scale / 1024;
        fill(c, px - dot, py - dot, px + dot, py + dot, FM_FILM_PLOT_INK, 255);
    }
}

/* Chroma: a ring of points after the 2x2 transform (unit circle = slot/2). */
void FM_FilmPlot_chroma(const struct FM_FilmPlot *c, const struct film_recipe *r, int thumb)
{
    static const short c16[16] = {1024,946,724,392,0,-392,-724,-946,-1024,-946,-724,-392,0,392,724,946};
    int cx = c->width / 2, cy = c->height / 2, scale = c->height / 2 - 2, i;
    if (!thumb) {                        /* axes, and the unit circle (no change) dim */
        fill(c, 0, cy, c->width - 1, cy, FM_FILM_PLOT_INK, 70);
        fill(c, cx, 0, cx, c->height - 1, FM_FILM_PLOT_INK, 70);
        for (i = 0; i < 16; i += 2) {
            int px = cx + c16[i] * scale / 1024, py = cy - c16[(i + 4) % 16] * scale / 1024;
            fill(c, px - 1, py - 1, px + 1, py + 1, FM_FILM_PLOT_INK, 90);
        }
    }
    for (i = 0; i < 16; i += thumb ? 2 : 1) {
        int x = c16[i], y = c16[(i + 4) % 16];
        int u = (r->chroma[0] * x + r->chroma[1] * y) / 1024;
        int v = (r->chroma[2] * x + r->chroma[3] * y) / 1024;
        int px = cx + u * scale / 1024, py = cy - v * scale / 1024;
        fill(c, px - 2, py - 2, px + 2, py + 2, FM_FILM_PLOT_INK, 255);
    }
}

/* Saturation by brightness: five bands between the four edges, bar height
 * the band's saturation. */
/* Saturation by brightness. Top: one bar per band (1 to 5, dark to light),
 * height its saturation around the dim x1.00 line, the selected band in
 * accent. Bottom: a dark-to-light luma strip with the four edges as ticks
 * and the selected band's tones underlined, so bands whose edges meet
 * (Classic Neg.'s neutral bands) still show as five bars. */
void FM_FilmPlot_luma(const struct FM_FilmPlot *c, const struct film_recipe *r, int selected, int thumb)
{
    int w = c->width, h = c->height, edges[6], z, k;
    int strip = thumb ? 0 : 14, base = h - 3 - (thumb ? 0 : strip + 6), unit = (base - 4) / 2, slot = w / 5;
    edges[0] = 0; edges[5] = 256;
    for (z = 0; z < 4; z++) edges[z + 1] = r->bounds[z];
    fill(c, 0, base, w - 1, base, FM_FILM_PLOT_INK, thumb ? 128 : 255);
    if (!thumb) fill(c, 0, base - unit, w - 1, base - unit, FM_FILM_PLOT_INK, 110);   /* x1.00 */
    for (z = 0; z < 5; z++) {
        int x0 = z * slot + (thumb ? 1 : 6), x1 = (z + 1) * slot - (thumb ? 2 : 6), bar = r->gains[z] * unit / 256;
        enum FM_FilmPlotRole role = z == selected ? FM_FILM_PLOT_ACCENT : FM_FILM_PLOT_INK;
        if (bar > base - 2) bar = base - 2;
        fill(c, x0, base - bar, x1, base - 1, role, z == selected ? 170 : thumb ? 110 : 80);
        fill(c, x0, base - bar - 2, x1, base - bar, role, 255);
    }
    if (thumb) return;
    for (k = 0; k < 16; k++)             /* luma strip */
        fill(c, k * w / 16, h - strip, (k + 1) * w / 16 - 1, h - 1, FM_FILM_PLOT_INK, 8 + k * 15);
    for (z = 1; z < 5; z++)
        fill(c, edges[z] * w / 256 - 1, h - strip - 4, edges[z] * w / 256 + 1, h - 1, FM_FILM_PLOT_ACCENT, 255);
    if (selected >= 0 && edges[selected + 1] > edges[selected])
        fill(c, edges[selected] * w / 256, h - strip - 6, edges[selected + 1] * w / 256 - 1, h - strip - 4, FM_FILM_PLOT_ACCENT, 255);
}
