/* A short series leaves things in front and behind blurred in every picture: the least blurred picture keeps them. */
#include "fm_focus_merge.h"
#include "row_crews.h"

enum { WIDTH = 1024, HEIGHT = 512, COLUMNS = WIDTH / 4, ROWS = HEIGHT / 4, INSET = 12, LESS = 24, MORE = 30 };

static int noise(unsigned int x, unsigned int y, unsigned int seed)
{
    unsigned int v = x * 0x9e3779b1u ^ y * 0x85ebca6bu ^ seed;
    v = (v ^ v >> 15) * 0x2c1b3c6du;
    v = (v ^ v >> 12) * 0x297a2d39u;
    return (int)((v ^ v >> 15) % 7u) - 3;
}

static void fill(unsigned char *pixels, int radius)
{
    int x, y, i;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x) {
            int sum = 0;
            for (i = -radius; i <= radius; ++i) /* stripes 64 pixels wide */
                sum += (x + i + 64) / 64 % 2 ? 150 : 60;
            pixels[(y * WIDTH + (x & ~1)) * 2 + (x & 1)] = (unsigned char)(
                sum / (2 * radius + 1) + noise((unsigned int)x, (unsigned int)y, (unsigned int)radius)); /* Y0 Y1 Cb Cr */
            pixels[(y * WIDTH + (x & ~1)) * 2 + 2 + (x & 1)] = 128;
        }
}

static void check(const unsigned char *first, const unsigned char *second, int taken)
{
    static unsigned char mask[(ROWS + 2) * (COLUMNS + 1)];
    const struct FM_RowCrew crew = {run_alone};
    struct FM_FocusMerge *merge;
    const struct FM_FocusMergePicture a = {first, WIDTH * 2}, b = {second, WIDTH * 2};
    void *workspace;
    int x, y;
    assert(!posix_memalign(&workspace, LINE, FM_FocusMerge_bytes(WIDTH, HEIGHT)));
    merge = FM_FocusMerge_first(workspace, WIDTH, HEIGHT, &a, &crew);
    assert(merge && FM_FocusMerge_look(merge, &b, &crew));
    FM_FocusMerge_add(merge, 0, mask, COLUMNS + 1);
    for (y = INSET; y < ROWS - INSET; ++y)
        for (x = INSET; x < COLUMNS - INSET; ++x)
            assert(mask[y * (COLUMNS + 1) + x] == taken);
    free(workspace);
}

int main(void)
{
    static unsigned char less[WIDTH * HEIGHT * 2], more[WIDTH * HEIGHT * 2];
    fill(less, LESS);
    fill(more, MORE);
    check(more, less, 255);
    check(less, more, 0);
    return 0;
}
