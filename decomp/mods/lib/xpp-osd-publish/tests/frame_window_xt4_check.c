/* frame_window_xt4_212.c against a fake stock: which pool rows it withholds, and how a layout
 * switch hands the window over. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static unsigned char layout;
static unsigned int free_asks, sleeps, held_ticks, layout_calls, ours_during_switch, told, told_layout;
static unsigned int unlocks;
static int stock_free(const void *row, unsigned int argument) { (void)row; free_asks++; return argument == 7u ? 7 : 1; }
int xpp_osd_publish_xt4_window_ours(void);
static void stock_set_layout(unsigned int value)
{
    ++layout_calls;
    assert(told == layout_calls && told_layout == value);    /* whoever holds picture memory knew first */
    ours_during_switch = (unsigned int)xpp_osd_publish_xt4_window_ours();
    layout = (unsigned char)value;
}
static unsigned int _tx_thread_sleep(unsigned long ticks)
{
    sleeps += (unsigned int)ticks;
    if (held_ticks) --held_ticks;
    return 0;
}
#define XT4_STOCK_LAYOUT layout
#define XT4_STOCK_SLOT_FREE stock_free
#define XT4_STOCK_SET_LAYOUT stock_set_layout
#include "../xp4/frame_window_xt4_212.c"

static void changing(const struct FM_XppOSDLayoutChanging *event)
{
    ++told;
    told_layout = event->layout;
}
FM_ON(FM_XppOSDLayoutChanging, changing);

int xpp_osd_publish_try_lock(void) { return held_ticks == 0; }
void xpp_osd_publish_unlock(void) { ++unlocks; }

static int answer(unsigned int bank, uint32_t address, uint32_t bytes, uint32_t pitch, uint32_t height)
{
    struct xt4_pool_row row = {.bank = (unsigned char)bank, .address = address, .bytes = bytes,
                               .pitch = pitch, .height = height};
    return xpp_osd_publish_xt4_slot_free(&row, 0);
}

int main(void)
{
    const uint32_t low = XT4_FRAME_WINDOW, high = low + XT4_FRAME_WINDOW_BYTES;
    static const unsigned char ours[] = {0, 1, 5}, stocks[] = {2, 3, 4, 6, 7, 8, 255};
    unsigned int i;

    for (i = 0; i < sizeof ours; ++i) {
        layout = ours[i];
        assert(xpp_osd_publish_xt4_window_ours());
        assert(!answer(0, low, 0x600000, 0, 0));              /* pool 0x53's slot 62 */
        assert(!answer(0, low - 0x470000, 0x98e000, 0, 0));   /* pool 0x2b's slot 40 */
        assert(!answer(0, high - 1, 1, 0, 0) && !answer(0, low, 1, 0, 0));
        assert(!answer(0, low - 0x1000, 1, 0x100, 0x11));     /* pitch * height reaches in */
        assert(answer(0, low - 0x1000, 0x1000, 0, 0) == 1);   /* ends where the window starts */
        assert(answer(0, high, 0x600000, 0, 0) == 1);         /* starts where it ends */
        assert(answer(0, low - 0x1000, 0x600000, 0x100, 0x10) == 1);   /* pitch * height stops short */
        assert(answer(1, low, 0x600000, 0, 0) == 1);          /* another DRAM bank */
    }
    for (i = 0; i < sizeof stocks; ++i) {
        layout = stocks[i];
        assert(!xpp_osd_publish_xt4_window_ours());
        assert(answer(0, low, 0x600000, 0, 0) == 1);
    }
    /* Any other row gets stock's own answer, with stock's argument. */
    layout = 0;
    free_asks = 0;
    {
        struct xt4_pool_row row = {.bank = 0, .address = 0x2023a000u, .bytes = 0x600000u};
        assert(xpp_osd_publish_xt4_slot_free(&row, 7u) == 7 && free_asks == 1);
    }

    /* Stills to movie and back: nothing waits, the window stays ours throughout. */
    held_ticks = 3;
    xpp_osd_publish_xt4_set_layout(5);
    assert(layout == 5 && layout_calls == 1 && sleeps == 0 && ours_during_switch);
    xpp_osd_publish_xt4_set_layout(0x100u);                  /* stock passes a byte */
    assert(layout == 0 && xpp_osd_publish_xt4_window_ours());

    /* To panorama: refused to painters first, then the paint in flight ends, then stock switches. */
    xpp_osd_publish_xt4_set_layout(2);
    assert(layout == 2 && sleeps == 3 && unlocks == 1 && !ours_during_switch);
    assert(!xpp_osd_publish_xt4_window_ours());
    xpp_osd_publish_xt4_set_layout(0);
    assert(xpp_osd_publish_xt4_window_ours());

    /* A lock that is never dropped delays stock by a bounded time. */
    sleeps = 0;
    held_ticks = 1000;
    xpp_osd_publish_xt4_set_layout(6);
    assert(layout == 6 && sleeps == XT4_PAINT_WAIT_TICKS && unlocks == 1);
    puts("frame window: ok");
    return 0;
}
