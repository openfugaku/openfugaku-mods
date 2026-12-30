/* One texture, sharp on the left in the first picture and on the right in the second: the mask takes the right half, and
 * is the same when two lanes share the rows. */
#include "fm_focus_merge.h"
#include "row_crews.h"

enum { WIDTH = 1024, HEIGHT = 512, COLUMNS = WIDTH / 4, ROWS = HEIGHT / 4, PITCH = COLUMNS + 32, INSET = 8, RADIUS = 3 };

static int texture(int x, int y)
{
    unsigned int v = (unsigned int)(x / 2) * 0x9e3779b1u ^ (unsigned int)(y / 2) * 0x85ebca6bu;
    v = (v ^ v >> 15) * 0x2c1b3c6du;
    return 60 + (int)((v ^ v >> 13) % 120u);
}

static void fill(unsigned char *pixels, int sharp_right)
{
    int x, y, i, j;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x) {
            int sum = 0;
            if (sharp_right == (x >= WIDTH / 2))
                sum = texture(x, y);
            else {
                for (j = -RADIUS; j <= RADIUS; ++j)
                    for (i = -RADIUS; i <= RADIUS; ++i)
                        sum += texture(x + i + 16, y + j + 16);
                sum /= (2 * RADIUS + 1) * (2 * RADIUS + 1);
            }
            pixels[(y * WIDTH + (x & ~1)) * 2 + (x & 1)] = (unsigned char)sum; /* Y0 Y1 Cb Cr */
            pixels[(y * WIDTH + (x & ~1)) * 2 + 2 + (x & 1)] = 128;
        }
}

static void merge(const unsigned char *first, const unsigned char *second, int apart, unsigned char *mask)
{
    const struct FM_FocusMergePicture a = {first, WIDTH * 2}, b = {second, WIDTH * 2};
    unsigned int bytes = FM_FocusMerge_bytes(WIDTH, HEIGHT), mask_bytes = (ROWS + 2) * PITCH;
    void *shared;
    struct apart two = {{run_apart}, 0, bytes + mask_bytes};
    const struct FM_RowCrew one = {run_alone}, *crew = apart ? &two.crew : &one;
    struct FM_FocusMerge *m;
    assert(!posix_memalign(&shared, LINE, two.bytes));
    memset(shared, 0xa5, two.bytes);
    two.shared = shared;
    m = FM_FocusMerge_first(two.shared + mask_bytes, WIDTH, HEIGHT, &a, crew);
    assert(m && FM_FocusMerge_look(m, &b, crew));
    FM_FocusMerge_add(m, INSET, two.shared, PITCH);
    memcpy(mask, shared, mask_bytes);
    free(shared);
}

int main(void)
{
    static unsigned char first[WIDTH * HEIGHT * 2], second[WIDTH * HEIGHT * 2], mask[(ROWS + 2) * PITCH], same[(ROWS + 2) * PITCH];
    int x, y;

    assert(!FM_FocusMerge_bytes(WIDTH + 2, HEIGHT) && !FM_FocusMerge_bytes(64, 64));
    fill(first, 0);
    fill(second, 1);
    merge(first, second, 0, mask);
    merge(first, second, 1, same);
    for (y = 0; y < ROWS + 2; ++y)
        assert(!memcmp(mask + y * PITCH, same + y * PITCH, COLUMNS + 1));
    for (y = INSET; y < ROWS - INSET; ++y)
        for (x = INSET; x < COLUMNS - INSET; ++x) {
            int weight = mask[y * PITCH + x];
            if (x < COLUMNS / 2 - 10)
                assert(weight == 0);
            else if (x >= COLUMNS / 2 + 10)
                assert(weight == 255);
        }
    for (x = 0; x <= COLUMNS; ++x)
        assert(mask[x] == 0 && mask[ROWS * PITCH + x] == mask[(ROWS - 1) * PITCH + x]);
    return 0;
}
