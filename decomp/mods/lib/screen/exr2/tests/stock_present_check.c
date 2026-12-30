/* The frame of stock's that takes the panel from a closed layer. */
#include "stock_present.h"
#include "utest.h"

UTEST(stock_present, a_whole_scene_is_drawn_at_once)
{
    struct StockPresent present = {0};
    ASSERT_FALSE(StockPresent_waits(&present));
    ASSERT_FALSE(StockPresent_updated(&present));
}

/* X-E2S: a frame drawn during the update lacked the histogram plot. */
UTEST(stock_present, a_frame_waits_for_the_update_to_end)
{
    struct StockPresent present = {.updating = 1};
    ASSERT_TRUE(StockPresent_waits(&present));
    ASSERT_TRUE(StockPresent_updated(&present));
    ASSERT_FALSE(StockPresent_waits(&present));
    ASSERT_FALSE(StockPresent_updated(&present));
}

/* Stock updates again before each message is taken: the panel must not keep
 * the layer's last frame for as long as that goes on. */
UTEST(stock_present, a_frame_waits_for_one_update_at_most)
{
    struct StockPresent present = {.updating = 1};
    ASSERT_TRUE(StockPresent_waits(&present));
    ASSERT_TRUE(StockPresent_updated(&present));
    present.updating = 1;
    ASSERT_FALSE(StockPresent_waits(&present));
    ASSERT_FALSE(StockPresent_updated(&present));
    /* The next frame waits for its own. */
    present.updating = 1;
    ASSERT_TRUE(StockPresent_waits(&present));
}

UTEST(stock_present, a_failed_frame_is_presented_after_the_next_update)
{
    struct StockPresent present = {0};
    ASSERT_FALSE(StockPresent_waits(&present));
    present.owed = 1;
    present.updating = 1;
    ASSERT_TRUE(StockPresent_updated(&present));
    ASSERT_FALSE(StockPresent_waits(&present));
}

UTEST_MAIN()
