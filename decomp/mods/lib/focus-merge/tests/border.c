/* A shot reduced to the stack's field of view keeps stale pixels in the border the scaler leaves alone. A blurred shot
 * mixed into a sharp stack should leave it as it is; with something sharp in that border the merge takes the seam for
 * detail and mixes the blur in up to ~200 pixels from it. The stack's own pixels in the border keep most of it out. */
#include "fm_focus_merge.h"
#include "fm_image_scale_platform.h"
#include "row_crews.h"

enum { WIDTH = 1024, HEIGHT = 512, COLUMNS = WIDTH / 4, ROWS = HEIGHT / 4, PITCH = COLUMNS + 32, EXTRA = 4, SCALE = 4300 };

static int texture(int x, int y, unsigned int seed)
{
    unsigned int v = (unsigned int)(x / 2) * 0x9e3779b1u ^ (unsigned int)(y / 2) * 0x85ebca6bu ^ seed;
    v = (v ^ v >> 15) * 0x2c1b3c6du;
    return 60 + (int)((v ^ v >> 13) % 120u);
}

int FM_ImageScalePlatform_run(const struct FM_ImageScaleJob *job, unsigned int inset_x, unsigned int inset_y,
                              unsigned int milliseconds)
{
    (void)job, (void)inset_x, (void)inset_y, (void)milliseconds;
    return 0;
}

/* Sharp, or blurred over a 7 x 7 box. */
static void paint(unsigned char *pixels, int sharp, unsigned int seed)
{
    int x, y, i, j;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x) {
            int sum = 0;
            if (sharp)
                sum = texture(x, y, seed);
            else {
                for (j = -3; j <= 3; ++j)
                    for (i = -3; i <= 3; ++i)
                        sum += texture(x + i, y + j, seed);
                sum /= 49;
            }
            pixels[(y * WIDTH + (x & ~1)) * 2 + (x & 1)] = (unsigned char)sum;
            pixels[(y * WIDTH + (x & ~1)) * 2 + 2 + (x & 1)] = 128;
        }
}

/* stack += (shot - stack) * mask / 256, the mask read bilinearly at (x / 4, y / 4), as fm_focus_merge.h says. */
static void mix(unsigned char *stack, const unsigned char *shot, const unsigned char *mask)
{
    int x, y, i;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH * 2; ++x) {
            int px = x / 2, mx = px / 4, my = y / 4, fx = px % 4, fy = y % 4;
            int top = mask[my * PITCH + mx] * (4 - fx) + mask[my * PITCH + mx + 1] * fx;
            int bottom = mask[(my + 1) * PITCH + mx] * (4 - fx) + mask[(my + 1) * PITCH + mx + 1] * fx;
            int weight = (top * (4 - fy) + bottom * fy) / 16;
            i = y * WIDTH * 2 + x;
            stack[i] = (unsigned char)(stack[i] + ((shot[i] - stack[i]) * weight + 128) / 256);
        }
}

/* How many stack bytes change when the blurred shot is mixed in. */
static int stack_changes(int fill)
{
    static unsigned char stack[WIDTH * HEIGHT * 2], before[WIDTH * HEIGHT * 2], shot[WIDTH * HEIGHT * 2],
        stale[WIDTH * HEIGHT * 2], mask[(ROWS + 2) * PITCH];
    const struct FM_ImageScaleJob job = {stale, shot, WIDTH * 2, WIDTH, HEIGHT, SCALE};
    const struct FM_FocusMergePicture far = {stack, WIDTH * 2}, near = {shot, WIDTH * 2};
    const struct FM_RowCrew one = {run_alone};
    int across = (int)FM_ImageScale_inset(WIDTH, SCALE), down = (int)FM_ImageScale_inset(HEIGHT, SCALE), changed = 0, x, y;
    struct FM_FocusMerge *m;
    void *workspace;

    paint(stack, 1, 1);
    paint(shot, 0, 1);
    paint(stale, 1, 2); /* what an earlier shot left there */
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x)
            if (x < across || x >= WIDTH - across || y < down || y >= HEIGHT - down)
                memcpy(shot + (y * WIDTH + x) * 2, stale + (y * WIDTH + x) * 2, 2);
    if (fill)
        FM_ImageScale_fillBorder(&job, stack, EXTRA);
    memcpy(before, stack, sizeof stack);
    assert(!posix_memalign(&workspace, LINE, FM_FocusMerge_bytes(WIDTH, HEIGHT)));
    m = FM_FocusMerge_first(workspace, WIDTH, HEIGHT, &far, &one);
    assert(m && FM_FocusMerge_look(m, &near, &one));
    FM_FocusMerge_add(m, (unsigned int)across + EXTRA, mask, PITCH);
    free(workspace);
    mix(stack, shot, mask);
    for (x = 0; x < WIDTH * HEIGHT * 2; ++x)
        changed += stack[x] != before[x];
    return changed;
}

int main(void)
{
    int stale = stack_changes(0), filled = stack_changes(1);
    assert(filled * 3 < stale); /* 312544 and 85673 bytes; 10083 with no stale border at all */
    return 0;
}
