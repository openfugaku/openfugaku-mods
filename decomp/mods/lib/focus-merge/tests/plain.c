/* Texture on the left, sharp only in the second picture, and a plain right side a little brighter in the second: the
 * mask fades from one picture to the other across the plain side instead of switching in one step. */
#include "fm_focus_merge.h"
#include "row_crews.h"

enum { WIDTH = 1024, HEIGHT = 512, COLUMNS = WIDTH / 4, ROWS = HEIGHT / 4, INSET = 12, RADIUS = 3, EDGE = WIDTH / 4 };

static int texture(int x, int y)
{
    unsigned int v = (unsigned int)(x / 2) * 0x9e3779b1u ^ (unsigned int)(y / 2) * 0x85ebca6bu;
    v = (v ^ v >> 15) * 0x2c1b3c6du;
    return 60 + (int)((v ^ v >> 13) % 120u);
}

static void fill(unsigned char *pixels, int sharp, int plain)
{
    int x, y, i, j;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x) {
            int sum = plain;
            if (x < EDGE && sharp)
                sum = texture(x, y);
            else if (x < EDGE) {
                for (sum = 0, j = -RADIUS; j <= RADIUS; ++j)
                    for (i = -RADIUS; i <= RADIUS; ++i)
                        sum += texture(x + i, y + j);
                sum /= (2 * RADIUS + 1) * (2 * RADIUS + 1);
            }
            pixels[(y * WIDTH + (x & ~1)) * 2 + (x & 1)] = (unsigned char)sum; /* Y0 Y1 Cb Cr */
            pixels[(y * WIDTH + (x & ~1)) * 2 + 2 + (x & 1)] = 128;
        }
}

int main(void)
{
    static unsigned char first[WIDTH * HEIGHT * 2], second[WIDTH * HEIGHT * 2], mask[(ROWS + 2) * (COLUMNS + 1)];
    const struct FM_RowCrew crew = {run_alone};
    const struct FM_FocusMergePicture a = {first, WIDTH * 2}, b = {second, WIDTH * 2};
    struct FM_FocusMerge *m;
    void *workspace;
    int x, y, step = 0;
    fill(first, 0, 120);
    fill(second, 1, 124);
    assert(!posix_memalign(&workspace, LINE, FM_FocusMerge_bytes(WIDTH, HEIGHT)));
    m = FM_FocusMerge_first(workspace, WIDTH, HEIGHT, &a, &crew);
    assert(m && FM_FocusMerge_look(m, &b, &crew));
    FM_FocusMerge_add(m, 0, mask, COLUMNS + 1);
    for (y = INSET; y < ROWS - INSET; ++y) {
        const unsigned char *row = mask + y * (COLUMNS + 1);
        assert(row[EDGE / 8] == 255);
        for (x = EDGE / 4; x < COLUMNS - INSET; ++x)
            step = row[x - 1] - row[x] > step ? row[x - 1] - row[x] : step;
    }
    assert(step <= 16);
    free(workspace);
    return 0;
}
