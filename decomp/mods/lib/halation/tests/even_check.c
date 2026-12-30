/* The even light (FM_HALATION_EVEN, the X-T4): what glows, how evenly, and that every way through gives the same bytes.
 * One compile unit with the X-Processor body, so the mask runs whole and in steps. The picture is a 6240 x 4160 one at
 * about a quarter of its size: 1440 x 960 with cells of 4. */
#include "../xpp/halation_regs.c"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(FM_HALATION_EVEN, "the build checks the even light");
enum { WIDTH = 1440, HEIGHT = 960, STRIDE = WIDTH * 2, COLUMNS = 360, ROWS = 240, CELLS = COLUMNS * ROWS };
static _Alignas(64) unsigned char before[STRIDE * HEIGHT], after[STRIDE * HEIGHT];
static _Alignas(64) u16 planes[4][CELLS], light[CELLS];
static _Alignas(64) u32 columns[COLUMNS], accumulators[2 * COLUMNS];
static _Alignas(64) struct x70_halo_tables tables;
static const struct x70_halo_workspace workspace = {{planes[0], planes[1], planes[2], planes[3]}, CELLS, columns, COLUMNS};
static const struct x70_halo_raster raster = {after, WIDTH, HEIGHT, STRIDE};

static void point(int x, int y, int code) { before[y * STRIDE + (x & ~1) * 2 + (x & 1)] = (unsigned char)code; }

static void box_of(int x0, int y0, int x1, int y1, int code)
{
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) point(x, y, code);
}

static void fill(int code)
{
    memset(before, 128, sizeof before);
    box_of(0, 0, WIDTH, HEIGHT, code);
}

/* A box of one color, by the picture's own (JPEG) YCbCr. */
static void colored(int x0, int y0, int x1, int y1, int r, int g, int b)
{
    int luma = (77 * r + 150 * g + 29 * b + 128) >> 8;
    int cb = 128 + (b - luma) * 144 / 256, cr = 128 + (r - luma) * 183 / 256;
    box_of(x0, y0, x1, y1, luma);
    for (int y = y0; y < y1; ++y)
        for (int x = x0 & ~1; x < x1; x += 2) {
            before[y * STRIDE + x * 2 + 2] = (unsigned char)cb;
            before[y * STRIDE + x * 2 + 3] = (unsigned char)cr;
        }
}

/* One shot, every way: the lit cells, with the picture in `after`. */
static int shoot(u32 strength, u32 color, u32 size)
{
    struct x70_halo_config config;
    int lit, steps = 0;
    assert(!x70_halo_setting_config(strength, color, size, WIDTH, &config));
    assert(config.reduction == 4 && config.threshold == 185);
    assert(!x70_halo_prepare(&config, &tables));
    memcpy(after, before, sizeof after);
    /* In steps, extraction by rows. */
    for (u32 y = 0; y < HEIGHT; y += 16) xpp_halo_extract_rows(&raster, &tables, &workspace, y, y + 16, accumulators);
    for (u32 step = 0; step < X70_HALO_MASK_STEPS; ++step) steps = x70_halo_mask_step(&raster, &tables, &workspace, step);
    memcpy(light, planes[2], sizeof light);
    /* Whole, extraction in two parts. */
    memset(planes, 0x5a, sizeof planes);
    assert(!x70_halo_extract(&raster, &tables, &workspace, 0, 77, accumulators));
    assert(!x70_halo_extract(&raster, &tables, &workspace, 77, ROWS - 77, accumulators));
    lit = x70_halo_mask(&raster, &tables, &workspace);
    assert(lit == steps && !memcmp(light, planes[2], sizeof light));
    assert(x70_halo_composite(&raster, &tables, &workspace, 0, ROWS + 1) >= 0);
    return lit;
}

/* The luma added over a small patch, in hundredths of a code. */
static int added(int x, int y)
{
    int sum = 0;
    for (int j = y - 4; j < y + 4; ++j)
        for (int i = x - 4; i < x + 4; ++i) {
            u32 at = (u32)j * STRIDE + ((u32)i & ~1u) * 2 + ((u32)i & 1);
            sum += after[at] - before[at];
        }
    return sum * 100 / 64;
}

/* A neon tube 60 pixels wide whose left half is clipped and whose right half is a rim of code 215, like the one the
 * old rule lit on one side only. */
static void tube(void)
{
    static const struct { u32 strength, color, size; int away; } looks[] = {{3, 2, 2, 12}, {3, 0, 1, 10}, {2, 0, 0, 7}};
    fill(20);
    box_of(700, 100, 730, 860, 255);
    box_of(730, 100, 760, 860, 215);
    for (u32 k = 0; k < sizeof looks / sizeof *looks; ++k) {
        int left, right;
        assert(shoot(looks[k].strength, looks[k].color, looks[k].size) > 0);
        left = added(700 - looks[k].away, 480);
        right = added(760 + looks[k].away - 1, 480);
        assert(left > 300 && right > 300 && left * 3 > right * 2 && right * 3 > left * 2);
    }
}

/* A large light is held back to about a small lamp's glow, and still grows with the strength. */
static void large_light(void)
{
    int lamp, tube_left, last = 0;
    fill(20);
    box_of(300, 470, 312, 482, 255);
    box_of(900, 100, 960, 860, 255);
    for (u32 strength = 1; strength < X70_HALO_STRENGTHS; ++strength) {
        assert(shoot(strength, 2, 2) > 0);
        lamp = added(300 - 6, 476);
        tube_left = added(900 - 6, 480);
        assert(tube_left > last && tube_left > 100 && tube_left < lamp * 2);
        last = tube_left;
    }
}

/* The glow changes gently with a light's size: discs, each half as large again, from a lamp to a wall of light. */
static void sizes(void)
{
    static const int radius[] = {5, 8, 12, 18, 27, 40, 60, 90, 135, 160};
    int last = 0, first = 0;
    for (u32 k = 0; k < sizeof radius / sizeof *radius; ++k) {
        int r = radius[k], glow = 0;
        fill(20);
        for (int y = -r; y <= r; ++y)
            for (int x = -r; x <= r; ++x)
                if (x * x + y * y <= r * r) point(720 + x, 480 + y, 255);
        assert(shoot(3, 2, 2) > 0);
        for (int away = 5; away < 9; ++away)
            glow += added(720 - r - away, 480) + added(720 + r + away, 480) + added(720, 480 - r - away) + added(720, 480 + r + away);
#ifdef PRINT_SIZES
        printf("%d: %d\n", r, glow / 16);
#endif
        assert(glow * 100 > last * 76);
        if (r == 18) first = glow;
        last = glow;
    }
    assert(last * 4 > first && last * 4 < first * 3);       /* held back, but not away */
}

/* Windows from code 200 to 255 beside each other: the glow follows their light, and near ones glow about alike. */
static void window_row(void)
{
    int last = 0, first_full = 0, glow[12];
    fill(35);
    for (int k = 0; k < 12; ++k) box_of(60 + k * 112, 480, 88 + k * 112, 540, 200 + 5 * k);     /* small: larger ones are held back */
    assert(shoot(3, 2, 2) > 0);
    for (int k = 0; k < 12; ++k) {
        glow[k] = added(74 + k * 112, 548);
        assert(glow[k] >= last - 100);
        last = glow[k];
    }
    assert(glow[0] < 100 && glow[11] > 3000);
    for (int k = 0; k < 12; ++k) first_full += glow[k] > 300 && glow[k] < glow[11] * 9 / 10;
    assert(first_full >= 1);                /* between none and full; the codes in between: one_window */
}

/* Alone, a window's glow starts from nothing and rises over several codes. */
static void one_window(void)
{
    int last = 0, between_ends = 0, most;
    for (int code = 232; code <= 255; ++code) {
        int glow;
        fill(35);
        box_of(690, 480, 718, 540, code);
        (void)shoot(3, 2, 2);
        glow = added(704, 548);
        assert(glow >= last - 50 && (code > 240 || !glow));
        last = glow;
        between_ends += glow > 0 && glow < 4000;
    }
    most = last;
    assert(most > 4000 && between_ends >= 4);
}

/* Bright things that are no lights: the picture is unchanged. */
static void nothing_glows(void)
{
    fill(250);                              /* a white wall with dark things on it */
    for (int k = 0; k < 9; ++k) box_of(80 + k * 150, 100 + k * 80, 110 + k * 155, 190 + k * 80, 30);
    (void)shoot(4, 0, 2);
    assert(!memcmp(before, after, sizeof after));
    fill(232);                              /* snow, a dark wood, no clipped white */
    box_of(200, 300, 700, 800, 30);
    assert(!shoot(4, 0, 2));
    fill(30);                               /* a white shirt before a dark wall */
    box_of(500, 400, 900, 960, 235);
    assert(!shoot(4, 0, 2));
    fill(0);
    assert(!shoot(4, 0, 2));
    fill(255);
    (void)shoot(4, 0, 2);
    assert(!memcmp(before, after, sizeof after));
}

/* A tube before a mid-grey wall glows on it as far as the wall lets it show, and white plastic lit by it, whose edge
 * clips, much less than the tube. */
static void tube_before_wall(void)
{
    int on_wall, by_tube, by_plastic;
    fill(112);
    box_of(700, 200, 722, 760, 255);
    assert(shoot(3, 2, 2) > 0);
    on_wall = added(700 - 6, 480);
    assert(on_wall > 400 && on_wall < 2000);
    fill(20);
    box_of(700, 100, 722, 860, 255);
    box_of(560, 300, 590, 860, 255);
    box_of(900, 600, 1080, 760, 205);           /* the plastic, 180 pixels (780 at full size) from the tube */
    for (int k = 0; k < 24; ++k) box_of(900 + k, 600, 901 + k, 760, k < 10 ? 255 : 255 - 3 * (k - 10));
    assert(shoot(3, 2, 2) > 0);
    by_tube = added(700 - 8, 680);
    by_plastic = added(900 - 8, 680);
    assert(by_tube > 1000 && by_plastic * 3 < by_tube);
}

/* A lamp's warm shade, its red clipped and its luma 241, glows by itself and as far along as it reaches; with the bulb in
 * its middle still evenly. */
static void colored_shade(void)
{
    for (int bulb = 0; bulb < 2; ++bulb) {
        int ends, middle;
        fill(12);
        colored(420, 440, 1020, 520, 254, 243, 190);
        if (bulb) colored(680, 440, 760, 520, 255, 255, 255);
        assert(shoot(3, 2, 2) > 0);
        ends = added(470, 440 - 8);
        middle = added(720, 440 - 8);
        assert(ends > 2000 && ends * 3 > middle * 2 && middle * 3 > ends * 2);
        assert(added(970, 440 - 8) * 10 > ends * 9);
    }
}

/* A cyan ring of light with a bright wall on one side and a dark body on the other: a soft glow on both, even along it. */
static void cyan_ring(void)
{
    int wall, dark;
    fill(148);
    box_of(720, 400, 1000, 560, 12);
    colored(710, 400, 720, 560, 219, 252, 251);
    assert(shoot(3, 2, 2) > 0);
    wall = added(710 - 5, 480);
    dark = added(720 + 8, 480);
    assert(wall > 30 && dark > 300 && dark < 5000);
    assert(added(720 + 8, 440) * 10 > dark * 7 && added(720 + 8, 520) * 10 > dark * 7);
}

/* Bright colored things clip a channel too, and are no lights. */
static void colored_things(void)
{
    static const int color[][3] = {{255, 214, 30}, {255, 238, 60}, {255, 40, 40}, {255, 170, 40}, {150, 205, 255}, {205, 230, 255}};
    for (u32 k = 0; k < sizeof color / sizeof *color; ++k)
        for (int background = 20; background <= 120; background += 100) {
            fill(background);
            colored(460, 280, 980, 700, color[k][0], color[k][1], color[k][2]);
            assert(!shoot(4, 0, 2));
        }
}

/* Small lamps, in the open, in a dim room and at the frame's corner; their glow grows with the strength. */
static void lamps(void)
{
    static const int at[][2] = {{300, 300}, {4, 4}, {WIDTH - 4, HEIGHT - 4}};
    for (int background = 20; background <= 60; background += 40)
        for (u32 k = 0; k < 3; ++k) {
            int last = 0, x = at[k][0], y = at[k][1];
            fill(background);
            box_of(x - 2, y - 2, x + 2, y + 2, 255);
            for (u32 strength = 1; strength < 5; ++strength) {
                int glow;
                assert(shoot(strength, 0, 1) > 0);
                glow = added(x < WIDTH / 2 ? x + 8 : x - 8, y < HEIGHT / 2 ? y + 8 : y - 8);
                assert(glow > last);
                last = glow;
            }
        }
}

/* Any bytes, and pictures of a few cells: nothing but the picture and the workspace is touched (run with sanitizers). */
static void anything(void)
{
    static const u16 sizes[][2] = {{2, 1}, {8, 8}, {12, 12}, {30, 18}, {200, 6}, {6, 200}, {1440, 960}};
    struct x70_halo_config config;
    for (u32 k = 0; k < sizeof sizes / sizeof *sizes; ++k)
        for (u32 scale = 64; scale <= 512; scale *= 2) {
            struct x70_halo_raster p = {after, sizes[k][0], sizes[k][1], STRIDE};
            srand(k);
            for (u32 i = 0; i < sizeof after; ++i) after[i] = (unsigned char)(rand() >> 7 | (rand() & 256 ? 224 : 0));
            assert(!x70_halo_setting_config(4, 1, 2, WIDTH, &config));
            config.scale = scale;
            assert(!x70_halo_prepare(&config, &tables));
            assert(x70_halo_process(&p, &tables, &workspace, accumulators) >= 0);
        }
}

int main(void)
{
    tube();
    large_light();
    sizes();
    window_row();
    one_window();
    nothing_glows();
    tube_before_wall();
    colored_shade();
    cyan_ring();
    colored_things();
    lamps();
    anything();
    return 0;
}
