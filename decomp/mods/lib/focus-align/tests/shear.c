/* The resize engine's scale and the two shears put a shot where the bilinear warp does: at the corners of the picture
 * that both cover, their luma and chroma lie within 0.1 pixel of each other, for a tripod's small turn and a hand's larger
 * one. The engine is modeled as an exact scale by its 1/4096 steps. Two lanes that see nothing of each other's rows give
 * the same picture as one, and both shears in one pass the same as two. */
#include "fm_focus_align.h"
#include "row_crews.h"
#include <math.h>
#include <stdio.h>

#define WIDTH 1632u
#define HEIGHT 1088u
#define PITCH (WIDTH * 2u)
#define PATCH 48 /* pixels a side of the measured corners */

static unsigned char shot[HEIGHT * PITCH] __attribute__((aligned(32))), scaled[HEIGHT * PITCH] __attribute__((aligned(32)));
static unsigned char spare[HEIGHT * PITCH] __attribute__((aligned(32))), warped[HEIGHT * PITCH] __attribute__((aligned(32)));
static unsigned char apart[HEIGHT * PITCH] __attribute__((aligned(32)));
static unsigned char fused[HEIGHT * PITCH + FM_FOCUS_ALIGN_RING_BYTES] __attribute__((aligned(32))); /* then its ring */

static double scene(double x, double y, double turn)
{
    double u = x * cos(turn) + y * sin(turn), v = y * cos(turn) - x * sin(turn);
    return 128 + 40 * sin(u * 0.11 + 0.4 * sin(v * 0.031)) + 40 * sin(v * 0.13 + 0.7 * sin(u * 0.023));
}

static void paint(void)
{
    unsigned int x, y;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; x += 2u) {
            unsigned char *word = shot + y * PITCH + x * 2u;
            word[0] = (unsigned char)(scene(x, y, 0) + 0.5);
            word[1] = (unsigned char)(scene(x + 1, y, 0) + 0.5);
            word[2] = (unsigned char)(scene(x + 0.5, y, 0.7) + 0.5);
            word[3] = (unsigned char)(scene(x + 0.5, y, -1.1) + 0.5);
        }
}

/* Channel 0 is luma (pixel x), 1 and 2 are Cb and Cr (sample x, two pixels wide). */
static double at(const unsigned char *p, int channel, int x, int y)
{
    return channel ? p[y * (int)PITCH + x * 4 + 1 + channel] : p[y * (int)PITCH + x / 2 * 4 + x % 2];
}

/* How far `moved` lies from `reference` in a patch, in pixels, by least squares on the reference's gradient; a difference
 * in brightness alone does not count. */
static double apart_by(const unsigned char *reference, const unsigned char *moved, int channel, int left, int top)
{
    double n = 0, sx = 0, sy = 0, sd = 0, xx = 0, xy = 0, yy = 0, xd = 0, yd = 0, dx, dy, det, unit = channel ? 2.0 : 1.0;
    int x, y, span = channel ? PATCH / 2 : PATCH;
    for (y = top; y < top + PATCH; ++y)
        for (x = left; x < left + span; ++x) {
            double gx = (at(reference, channel, x + 1, y) - at(reference, channel, x - 1, y)) / 2;
            double gy = (at(reference, channel, x, y + 1) - at(reference, channel, x, y - 1)) / 2;
            double d = at(moved, channel, x, y) - at(reference, channel, x, y);
            n += 1, sx += gx, sy += gy, sd += d;
            xx += gx * gx, xy += gx * gy, yy += gy * gy, xd += gx * d, yd += gy * d;
        }
    xx -= sx * sx / n, xy -= sx * sy / n, yy -= sy * sy / n, xd -= sx * sd / n, yd -= sy * sd / n;
    det = xx * yy - xy * xy;
    dx = (yy * xd - xy * yd) / det * unit;
    dy = (xx * yd - xy * xd) / det;
    return hypot(dx, dy);
}

static double check(double scale, double turn, double shift_x, double shift_y)
{
    const struct FM_RowCrew one = {run_alone};
    struct apart two = {{run_apart}, spare, sizeof spare};
    struct FM_FocusAlignMap map = {(float)(scale * cos(turn)), (float)(-scale * sin(turn)), (float)(scale * sin(turn)),
                                   (float)(scale * cos(turn)), (float)shift_x, (float)shift_y};
    float engine = (float)(floor((map.xx + map.yy) * 0.5 * 4096 + 0.5) / 4096);
    struct FM_FocusAlignMap scale_only = {engine, 0, 0, engine, 0, 0};
    struct FM_FocusAlignShears shears = FM_FocusAlign_shears(&map, engine, WIDTH, HEIGHT);
    int border = (int)FM_FocusAlign_border(&map, WIDTH, HEIGHT) + 8, corner, channel;
    double most = 0;
    assert(FM_FocusAlign_warp(&map, shot, warped, WIDTH, HEIGHT, PITCH, &one));
    assert(FM_FocusAlign_warp(&scale_only, shot, scaled, WIDTH, HEIGHT, PITCH, &one));
    assert(FM_FocusAlign_shiftRows(&shears.rows, scaled, spare, WIDTH, HEIGHT, PITCH, &two.crew));
    two.shared = apart;
    assert(FM_FocusAlign_shiftColumns(&shears.columns, spare, apart, WIDTH, HEIGHT, PITCH, &two.crew));
    two.shared = fused, two.bytes = sizeof fused;
    assert(FM_FocusAlign_shear(&shears, scaled, fused, fused + HEIGHT * PITCH, WIDTH, HEIGHT, PITCH, &two.crew) == 1);
    assert(!memcmp(apart, fused, HEIGHT * PITCH));
    memset(fused, 0, sizeof fused);
    assert(FM_FocusAlign_shear(&shears, scaled, fused, fused + HEIGHT * PITCH, WIDTH, HEIGHT, PITCH, &one) == 1);
    assert(!memcmp(apart, fused, HEIGHT * PITCH));
    assert(FM_FocusAlign_shiftRows(&shears.rows, scaled, spare, WIDTH, HEIGHT, PITCH, &one));
    assert(FM_FocusAlign_shiftColumns(&shears.columns, spare, scaled, WIDTH, HEIGHT, PITCH, &one));
    assert(!memcmp(apart, scaled, sizeof scaled));
    for (corner = 0; corner < 4; ++corner)
        for (channel = 0; channel < 3; ++channel) {
            int left = corner & 1 ? (int)WIDTH - border - PATCH : border, top = corner & 2 ? (int)HEIGHT - border - PATCH : border;
            double off = apart_by(warped, scaled, channel, channel ? left / 2 : left, top);
            most = off > most ? off : most;
        }
    printf("scale %.5f, turn %+.4f, shift %+.2f %+.2f: runs of %u and %u words, %.3f pixels from the warp\n", scale, turn,
           shift_x, shift_y, shears.rows.words, shears.columns.words, most);
    return most;
}

int main(void)
{
    paint();
    assert(check(1.0, 0.0, 0.0, 0.0) < 0.02);
    assert(check(1.0031, 0.0004, 1.3, -0.7) < 0.1);   /* a tripod */
    assert(check(0.9968, -0.0006, -3.6, 2.25) < 0.1);
    assert(check(1.0012, 0.012, -11.5, 17.25) < 0.1); /* a hand */
    assert(check(0.9991, -0.02, 6.75, -9.5) < 0.1);
    return 0;
}
