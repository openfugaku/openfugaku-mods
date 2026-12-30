/* Maps between shots, and the warp onto the farthest shot's places. The warp's rows are integer code with positions in
 * 1/65536 pixel and weights in 1/256. */
#include "fm_focus_align.h"

#define ONE 65536.0f
#define BORDER_STEP 16u
#define LIVE_ROWS 16u

static float size_of(float value) { return value < 0.0f ? -value : value; }
static int fixed(float value) { return (int)(value * ONE + (value < 0.0f ? -0.5f : 0.5f)); }

struct FM_FocusAlignMap FM_FocusAlign_follow(const struct FM_FocusAlignMap *m, const struct FM_FocusAlign *fit)
{
    float s = 1.0f + fit->scale, a = s, b = -s * fit->turn, c = s * fit->turn, d = s; /* the neighbors' matrix */
    struct FM_FocusAlignMap next = {a * m->xx + b * m->yx, a * m->xy + b * m->yy, c * m->xx + d * m->yx, c * m->xy + d * m->yy,
                                    a * m->shift_x + b * m->shift_y + fit->shift_x, c * m->shift_x + d * m->shift_y + fit->shift_y};
    return next;
}

static void place(const struct FM_FocusAlignMap *m, float x, float y, float *to_x, float *to_y)
{
    *to_x = m->xx * x + m->xy * y + m->shift_x;
    *to_y = m->yx * x + m->yy * y + m->shift_y;
}

float FM_FocusAlign_moved(const struct FM_FocusAlignMap *m, unsigned int width, unsigned int height)
{
    float half_x = (float)(width - 1u) * 0.5f, half_y = (float)(height - 1u) * 0.5f, k = (m->xx + m->yy) * 0.5f, most = 0.0f;
    int corner;
    for (corner = 0; corner < 4; ++corner) {
        float x = corner & 1 ? half_x : -half_x, y = corner & 2 ? half_y : -half_y, to_x, to_y, off;
        place(m, x, y, &to_x, &to_y);
        off = size_of(to_x - k * x) + size_of(to_y - k * y);
        most = off > most ? off : most;
    }
    return most;
}

unsigned int FM_FocusAlign_border(const struct FM_FocusAlignMap *m, unsigned int width, unsigned int height)
{
    float half_x = (float)(width - 1u) * 0.5f, half_y = (float)(height - 1u) * 0.5f;
    unsigned int border;
    for (border = 0; 2u * border < width && 2u * border < height; border += BORDER_STEP) {
        int corner, inside = 1;
        for (corner = 0; corner < 4; ++corner) {
            float x = half_x - (float)border, y = half_y - (float)border, to_x, to_y;
            place(m, corner & 1 ? x : -x, corner & 2 ? y : -y, &to_x, &to_y);
            inside &= to_x + half_x >= 0.0f && to_x + half_x <= (float)width - 2.0f && to_y + half_y >= 0.0f &&
                      to_y + half_y <= (float)height - 2.0f;
        }
        if (inside)
            return border;
    }
    return border;
}

struct warp {
    const unsigned char *source;
    unsigned char *output;
    unsigned int pitch, width, height;
    int xx, xy, yx, yy, x0, y0; /* the source place of output (0, 0), and its steps across and down */
};

static int clamp(int value, int last) { return value < 0 ? 0 : value > last ? last : value; }

/* Bilinear in a picture whose samples are `step` bytes apart, place in 1/65536. */
static unsigned int sample(const struct warp *w, const unsigned char *plane, int x, int y, int last_x, unsigned int step)
{
    int column = clamp(x >> 16, last_x - 1), row = clamp(y >> 16, (int)w->height - 2);
    unsigned int fx = x < 0 ? 0u : x >> 16 >= last_x ? 256u : (unsigned int)(x >> 8) & 255u;
    unsigned int fy = y < 0 ? 0u : y >> 16 >= (int)w->height - 1 ? 256u : (unsigned int)(y >> 8) & 255u;
    const unsigned char *a = plane + (unsigned int)row * w->pitch + (unsigned int)column * step, *b = a + w->pitch;
    unsigned int top = a[0] * (256u - fx) + a[step] * fx, bottom = b[0] * (256u - fx) + b[step] * fx;
    return (top * (256u - fy) + bottom * fy + 32768u) >> 16;
}

/* A luma sample of pixel i is at byte i / 2 * 4 + i % 2. */
static unsigned int luma(const struct warp *w, int x, int y)
{
    int column = clamp(x >> 16, (int)w->width - 2), row = clamp(y >> 16, (int)w->height - 2);
    unsigned int fx = x < 0 ? 0u : x >> 16 >= (int)w->width - 1 ? 256u : (unsigned int)(x >> 8) & 255u;
    unsigned int fy = y < 0 ? 0u : y >> 16 >= (int)w->height - 1 ? 256u : (unsigned int)(y >> 8) & 255u;
    const unsigned char *a = w->source + (unsigned int)row * w->pitch, *b = a + w->pitch;
    unsigned int left = (unsigned int)column / 2u * 4u + (unsigned int)column % 2u, right = left + 1u + (unsigned int)column % 2u * 2u;
    unsigned int top = a[left] * (256u - fx) + a[right] * fx, bottom = b[left] * (256u - fx) + b[right] * fx;
    return (top * (256u - fy) + bottom * fy + 32768u) >> 16;
}

static void warp_rows(const void *job, unsigned int first, unsigned int last, const struct FM_RowLane *lane)
{
    const struct warp *w = job;
    int chroma_last = (int)w->width / 2 - 1;
    unsigned int y, word;
    for (y = first; y < last; ++y) {
        unsigned char *out = w->output + y * w->pitch;
        int x = w->x0 + (int)y * w->xy, down = w->y0 + (int)y * w->yy;
        for (word = 0; word < w->width / 2u; ++word, out += 4) {
            int x1 = x + w->xx, y1 = down + w->yx;
            /* the chroma of a word lies between its two pixels; chroma sample k is at pixel 2k + 1/2 */
            int cx = ((x + x1) / 2 - 32768) / 2, cy = (down + y1) / 2;
            out[0] = (unsigned char)luma(w, x, down);
            out[1] = (unsigned char)luma(w, x1, y1);
            out[2] = (unsigned char)sample(w, w->source + 2, cx, cy, chroma_last, 4u);
            out[3] = (unsigned char)sample(w, w->source + 3, cx, cy, chroma_last, 4u);
            x = x1 + w->xx;
            down = y1 + w->yx;
        }
        if ((y - first) % LIVE_ROWS == LIVE_ROWS - 1u && !FM_RowLane_live(lane))
            return;
    }
}

FM_ROW_WORK(warp_rows);

int FM_FocusAlign_warp(const struct FM_FocusAlignMap *m, const unsigned char *source, unsigned char *output,
                       unsigned int width, unsigned int height, unsigned int pitch, const struct FM_RowCrew *crew)
{
    float half_x = (float)(width - 1u) * 0.5f, half_y = (float)(height - 1u) * 0.5f, x0, y0;
    struct warp w;
    place(m, -half_x, -half_y, &x0, &y0);
    w = (struct warp){source, output, pitch, width, height, fixed(m->xx), fixed(m->xy), fixed(m->yx), fixed(m->yy),
                      fixed(x0 + half_x), fixed(y0 + half_y)};
    return crew->run(crew, warp_rows, &w, sizeof w, height);
}
