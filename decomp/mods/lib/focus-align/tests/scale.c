/* A known scale, turn and shift between two pictures of the same scene comes back; pictures that do not belong together
 * are refused. The samples are the same when two lanes share the rows. A warp by the fitted map puts the second picture
 * back on the first. */
#include "fm_focus_align.h"
#include "row_crews.h"
#include <math.h>
#include <stdio.h>

#define WIDTH 1280u
#define HEIGHT 832u

/* Cells of 8 pixels, each another brightness, smoothly joined: detail at every place, as in a textured subject. */
static int noise;
static double cell(int i, int j)
{
    unsigned int h = (unsigned int)i * 73856093u ^ (unsigned int)j * 19349663u;
    h = (h ^ (h >> 13)) * 0x5bd1e995u;
    return 60 + (double)((h ^ (h >> 15)) % 140u);
}
static double scene(double x, double y)
{
    if (noise) {
        double u = (x + 2000) / 8 - 0.5, v = (y + 2000) / 8 - 0.5, fu, fv;
        int i = (int)floor(u), j = (int)floor(v);
        fu = u - i, fv = v - j;
        return (cell(i, j) * (1 - fu) + cell(i + 1, j) * fu) * (1 - fv) + (cell(i, j + 1) * (1 - fu) + cell(i + 1, j + 1) * fu) * fv;
    }
    return 120 + 25 * sin(x * 0.11 + 0.4 * sin(y * 0.031)) + 25 * sin(y * 0.13 + 0.7 * sin(x * 0.023)) + 15 * sin((x + y) * 0.05);
}

static unsigned char picture[HEIGHT][WIDTH * 2u];

static void *shoot(double scale, double turn, double shift_x, double shift_y, double gain, int lamp)
{
    unsigned int bytes = (FM_FocusAlign_bytes(WIDTH, HEIGHT) + LINE - 1u) & ~(LINE - 1u);
    const struct FM_RowCrew one = {run_alone};
    struct apart two = {{run_apart}, 0, bytes};
    void *samples, *same;
    unsigned int x, y;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x) {
            double px = (x - (WIDTH - 1) * 0.5 - shift_x) / scale, py = (y - (HEIGHT - 1) * 0.5 - shift_y) / scale;
            double across = px * cos(turn) + py * sin(turn), down = py * cos(turn) - px * sin(turn);
            double value = scene(across, down) * gain;
            if (lamp && hypot(across - 300, down - 100) < lamp)
                value = 255;
            picture[y][x * 2u - x % 2u] = (unsigned char)(value + 0.5);
            picture[y][(x & ~1u) * 2u + 2u + x % 2u] = 128;
        }
    assert(!posix_memalign(&samples, LINE, bytes) && !posix_memalign(&same, LINE, bytes));
    two.shared = same;
    assert(FM_FocusAlign_sample(samples, WIDTH, HEIGHT, picture[0], sizeof(picture[0]), &one));
    assert(FM_FocusAlign_sample(same, WIDTH, HEIGHT, picture[0], sizeof(picture[0]), &two.crew));
    assert(!memcmp(samples, same, HEIGHT / 32u * (29u * WIDTH + WIDTH / 4u) + 32u)); /* all but the working memory */
    free(same);
    return samples;
}

static const struct FM_FocusAlign none;

/* With two lanes that write only their own lines. */
static int fit_apart(const void *first, void *second, struct FM_FocusAlign *fit)
{
    struct apart two = {{run_apart}, 0, 0};
    two.shared = FM_FocusAlign_work(second, &two.bytes);
    return FM_FocusAlign_fit(first, second, &none, fit, &two.crew);
}

static struct FM_FocusAlign expect(void *first, void *second, double scale, double turn, double shift_x, double shift_y)
{
    struct FM_FocusAlign fit;
    assert(fit_apart(first, second, &fit) == 1);
    printf("scale %+.6f, turn %+.6f, shift %+.3f %+.3f\n", (double)fit.scale, (double)fit.turn, (double)fit.shift_x,
           (double)fit.shift_y);
    assert(fabs((double)fit.scale - scale) * WIDTH / 2 < 0.05 && fabs((double)fit.turn - turn) * WIDTH / 2 < 0.05);
    assert(fabs((double)fit.shift_x - shift_x) < 0.05 && fabs((double)fit.shift_y - shift_y) < 0.05);
    return fit;
}

/* Box-blurs the luma of the picture last shot, across then down, `radius` pixels each way; with `half`, only the right
 * half, as when the near shot is sharp on the left and the far one on the right. Returns new samples of it. */
static void *blurred(void *samples, int radius, int half)
{
    static double row[HEIGHT > WIDTH ? HEIGHT : WIDTH];
    const struct FM_RowCrew one = {run_alone};
    int x, y, i, from = half ? (int)WIDTH / 2 : 0;
#define LUMA(x, y) picture[y][(unsigned int)(x) * 2u - (unsigned int)(x) % 2u]
    for (y = 0; y < (int)HEIGHT; ++y) {
        for (x = 0; x < (int)WIDTH; ++x) {
            double total = 0;
            for (i = -radius; i <= radius; ++i)
                total += LUMA(x + i < 0 ? 0 : x + i >= (int)WIDTH ? (int)WIDTH - 1 : x + i, y);
            row[x] = total / (2 * radius + 1);
        }
        for (x = from; x < (int)WIDTH; ++x)
            LUMA(x, y) = (unsigned char)(row[x] + 0.5);
    }
    for (x = from; x < (int)WIDTH; ++x) {
        for (y = 0; y < (int)HEIGHT; ++y) {
            double total = 0;
            for (i = -radius; i <= radius; ++i)
                total += LUMA(x, y + i < 0 ? 0 : y + i >= (int)HEIGHT ? (int)HEIGHT - 1 : y + i);
            row[y] = total / (2 * radius + 1);
        }
        for (y = 0; y < (int)HEIGHT; ++y)
            LUMA(x, y) = (unsigned char)(row[y] + 0.5);
    }
#undef LUMA
    assert(FM_FocusAlign_sample(samples, WIDTH, HEIGHT, picture[0], sizeof(picture[0]), &one));
    return samples;
}

/* Mean luma difference, away from the border, between the first scene and the picture warped back by the fitted map. */
static double warped_back(const struct FM_FocusAlign *fit)
{
    static unsigned char first[HEIGHT][WIDTH * 2u], warped[HEIGHT][WIDTH * 2u];
    const struct FM_RowCrew one = {run_alone};
    struct FM_FocusAlignMap map = FM_FOCUS_ALIGN_SAME;
    double total = 0;
    unsigned int x, y, count = 0, border;
    memcpy(warped, picture, sizeof picture);
    free(shoot(1, 0, 0, 0, 1, 0));
    memcpy(first, picture, sizeof picture);
    memcpy(picture, warped, sizeof picture);
    map = FM_FocusAlign_follow(&map, fit);
    border = FM_FocusAlign_border(&map, WIDTH, HEIGHT);
    assert(FM_FocusAlign_warp(&map, picture[0], warped[0], WIDTH, HEIGHT, sizeof picture[0], &one));
    for (y = border + 2u; y < HEIGHT - border - 2u; ++y)
        for (x = border + 2u; x < WIDTH - border - 2u; ++x, ++count)
            total += fabs((double)warped[y][x * 2u - x % 2u] - first[y][x * 2u - x % 2u]);
    printf("warped back: border %u, mean difference %.3f\n", border, total / count);
    return total / count;
}

int main(void)
{
    struct FM_FocusAlign fit;
    void *first = shoot(1, 0, 0, 0, 1, 20);
    assert(!FM_FocusAlign_bytes(1288u, HEIGHT) && !FM_FocusAlign_bytes(WIDTH, 128u));
    expect(first, shoot(0.9981, 0, 0, 0, 1, 20), -0.0019, 0, 0, 0);
    expect(first, shoot(1.0012, 0, 0, 0, 1.02, 34), 0.0012, 0, 0, 0); /* another exposure, and the lamp's blur has grown */
    expect(first, shoot(1, 0, 1.5, -2.25, 1, 20), 0, 0, 1.5, -2.25);  /* the camera moved */
    expect(first, shoot(1.0007, 0.003, 7.5, -19.25, 1, 20), 0.0007, 0.003, 7.5, -19.25); /* and turned */
    fit = expect(first, shoot(0.9993, -0.0025, -12.0, 9.5, 1, 0), -0.0007, -0.0025, -12.0, 9.5);
    assert(warped_back(&fit) < 1.0);
    assert(fit_apart(first, shoot(1.03, 0, 0, 0, 1, 20), &fit) == 0);
    assert(fit_apart(first, shoot(1, 0, 0, 0, 0, 0), &fit) == 0);
    /* Shots that differ only in focus did not move, whichever is sharper, also when each is sharp on one side. */
    noise = 1;
    first = shoot(1, 0, 0, 0, 1, 0);
    expect(first, blurred(shoot(1, 0, 0, 0, 1, 0), 4, 0), 0, 0, 0, 0);
    expect(blurred(shoot(1, 0, 0, 0, 1, 0), 4, 0), shoot(1, 0, 0, 0, 1, 0), 0, 0, 0, 0);
    expect(first, blurred(shoot(1, 0, 0, 0, 1, 0), 4, 1), 0, 0, 0, 0);
    expect(blurred(shoot(1, 0, 0, 0, 1, 0), 4, 1), shoot(1, 0, 0, 0, 1, 0), 0, 0, 0, 0);
    return 0;
}
