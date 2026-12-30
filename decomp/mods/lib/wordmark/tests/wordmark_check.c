/* The wordmark's ink, as one element beside others: a rectangle per run of
 * wordmark.generated.h, in whole cells from the element's corner. */
#include "layout_fixture.h"
#include "fm_wordmark.h"
#include "wordmark.generated.h"

#define CELL 3u
#define LEFT 5
#define TOP 7
/* As many elements beside the mark as a body with 100 for a pass has room for. */
#define OTHERS 60u

static void scene(const void *props)
{
    (void)props;
    CLAY(CLAY_ID("page"), {.layout = {.padding = {LEFT, 0, TOP, 0}}}) {
        FM_Wordmark(CLAY_ID("mark"), CELL, (Clay_Color){10, 20, 30, 255});
        for (unsigned int i = 0; i < OTHERS; ++i) CLAY(CLAY_IDI("other", i), {0}) {}
    }
}

UTEST(wordmark, paints_its_runs_in_one_element)
{
    expect_result = utest_result;
    setup(128);
    const uint16_t page = add_layer(2, 0, 0, 400, 100);
    ASSERT_EQ(run(page, scene, 0), 0);
    ASSERT_EQ(tree.layers[page].model.content.count, FM_WORDMARK_RUN_COUNT);
    for (unsigned int i = 0; i < FM_WORDMARK_RUN_COUNT; ++i) {
        const struct Focal_DLItem *item = item_of(page, i);
        const uint8_t *run = FM_wordmarkRuns[i];
        const int cell = 8 * (int)CELL;
        const struct Focal_DLItem want = {
            .op = FOCAL_DL_RECT, .x = (int16_t)(8 * LEFT + cell * run[1]),
            .y = (int16_t)(8 * TOP + cell * run[0]), .w = (int16_t)(cell * run[2]),
            .h = (int16_t)cell, .rgba = 0xff1e140au};
        ASSERT_EQ(memcmp(item, &want, sizeof want), 0);
    }
}

UTEST_MAIN()
