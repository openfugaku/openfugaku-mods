/* Host check for the preview rows of a stretched still (../preview.h), for the 320x240 frame and the 640x480
 * one: which windows are rewritten, and where every output row comes from. */
#include "../preview.h"
#include <assert.h>
#include <string.h>

enum { WIDTH = XP4_STILL_PREVIEW_WIDTH, HEIGHT = XP4_STILL_PREVIEW_HEIGHT, STRIDE = WIDTH * 2, ORDER = 0x03020100,
       SCALE = WIDTH / 320 };

static _Alignas(4) unsigned char plane[HEIGHT * STRIDE];

/* Every row of the letterboxed picture holds its own number, scaled into a byte; the bars hold 255. */
static unsigned int level(unsigned int row)
{
    return (row - STRETCH_PREVIEW_ACTIVE_Y) / 2u;
}

static void fill(void)
{
    unsigned int row;
    for (row = 0; row < HEIGHT; row++) {
        int picture = row >= STRETCH_PREVIEW_ACTIVE_Y && row < STRETCH_PREVIEW_ACTIVE_Y + STRETCH_PREVIEW_ACTIVE_HEIGHT;
        memset(plane + row * STRIDE, picture ? (int)level(row) : 255, STRIDE);
    }
}

/* The byte of output row `row` is the source row it covers, `first` the first source row, within one level. */
static void check_rows(unsigned int at, unsigned int output, unsigned int first, unsigned int input)
{
    unsigned int row, byte;
    for (row = 0; row < output; row++) {
        int expected = (int)level(first + (2 * row + 1) * input / (2 * output));
        for (byte = 0; byte < STRIDE; byte++) {
            int difference = plane[(at + row) * STRIDE + byte] - expected;
            assert(difference >= -1 && difference <= 1);
        }
    }
}

int main(void)
{
    unsigned int frame[5] = {WIDTH, 0, 0, WIDTH, HEIGHT}, crop[5] = {WIDTH, 0, 59 * SCALE + SCALE - 1, WIDTH, 120 * SCALE};
    unsigned int window[5], row, byte, bar;
    struct stretch_preview plan;

    assert(STRETCH_PREVIEW_ACTIVE_Y == (WIDTH == 640 ? 27 : 13));
    assert(STRETCH_PREVIEW_ACTIVE_HEIGHT == (WIDTH == 640 ? 426 : 213));

    /* The whole frame: the picture's 3:2 rows at 1.5, centered, black bars, the window unchanged. */
    fill();
    memcpy(window, frame, sizeof window);
    plan = stretch_preview_plan(window, 150, 1);
    assert(plan.framed && plan.output == 142u * SCALE);
    assert(stretch_preview_apply(plane, window, plan, ORDER) && !memcmp(window, frame, sizeof window));
    bar = (HEIGHT - plan.output) / 2;
    check_rows(bar, plan.output, STRETCH_PREVIEW_ACTIVE_Y, STRETCH_PREVIEW_ACTIVE_HEIGHT);
    for (row = 0; row < HEIGHT; row++) {
        if (row >= bar && row < bar + plan.output) continue;
        for (byte = 0; byte < STRIDE; byte++)
            assert(plane[row * STRIDE + byte] == (byte % 4 < 2 ? 0 : 128));
    }

    /* A 65:24 window the still crop narrowed: its own rows only, the height reduced in steps of 8. */
    fill();
    memcpy(window, crop, sizeof window);
    plan = stretch_preview_plan(window, 150, 1);
    assert(!plan.framed && plan.output == 80u * SCALE);
    assert(stretch_preview_apply(plane, window, plan, ORDER));
    assert(window[4] == 80u * SCALE && window[2] == crop[2] && window[3] == WIDTH);
    check_rows(crop[2], plan.output, crop[2], crop[4]);
    assert(plane[(crop[2] - 1) * STRIDE] == level(crop[2] - 1));

    /* Left stock: a native 16:9 or 1:1 frame, no factor, a window with an x or outside the frame. */
    assert(!stretch_preview_plan(frame, 150, 0).output);
    assert(!stretch_preview_plan(frame, 100, 1).output);
    memcpy(window, crop, sizeof window);
    window[1] = 8;
    assert(!stretch_preview_plan(window, 150, 1).output);
    window[1] = 0;
    window[2] = HEIGHT - 8;
    assert(!stretch_preview_plan(window, 150, 1).output);
    return 0;
}
