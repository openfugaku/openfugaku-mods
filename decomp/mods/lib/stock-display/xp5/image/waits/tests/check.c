/* The request of a mod that asks stock for compositions again and again
 * (FM_StockDisplay_imagesComposeIfFree of ../../image.c with ../waits.c)
 * never waits, and gives way to stock: to a composition under way, to
 * stock's update end, to a task of stock's asleep in one of its waits for
 * the composing flag, and for good to stock's display end
 *. A model of the
 * kernel's ticks shows what the rule is for: a task of stock's that looks
 * at the flag every three ticks gets through at its next look, where
 * against a mod that asks whenever the flag is clear it never does. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "fm_stock_display_image.h"
#include "stock_display_xp5_image_target.generated.h"

volatile uint32_t check_busy, check_redraw, check_update_active;
volatile uint32_t check_open_count = 1;
extern volatile uint32_t FM_StockDisplayXp5_busyWaits;
int FM_StockDisplayXp5_stockWaits(void);

static uint32_t now_ms;
unsigned int FM_TimerClock_milliseconds(void);
unsigned int FM_TimerClock_milliseconds(void) { return now_ms; }

static int update_end_holds, semaphore_held, takes, gives, take_waited, wrong_semaphore;
static int flushes, flushes_without_semaphore, flushes_while_busy, flushed_with_redraw, delays;

int check_semaphore_take(uint32_t id, int32_t ticks)
{
    ++takes;
    wrong_semaphore += id != STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_END_SEMAPHORE;
    take_waited += ticks != 0;
    if (update_end_holds || semaphore_held)
        return -50;
    semaphore_held = 1;
    return 0;
}

int check_semaphore_give(uint32_t id)
{
    ++gives;
    wrong_semaphore += id != STOCK_DISPLAY_XP5_IMAGE_STOCK_UPDATE_END_SEMAPHORE;
    wrong_semaphore += !semaphore_held;
    semaphore_held = 0;
    return 0;
}

/* Stock's request: it marks a composition under way, as stock's does. */
int check_flush(void (*callback)(void))
{
    (void)callback;
    ++flushes;
    flushes_without_semaphore += !semaphore_held;
    flushes_while_busy += check_busy == 1;
    flushed_with_redraw += check_redraw != 0;
    check_redraw = 0;
    check_busy = 1;
    return 0;
}

int check_delay(uint32_t ticks) { (void)ticks; ++delays; return 0; }

/* The rest of what the part locates: not reached by a request. */
struct attributes;
void *check_create(const struct attributes *attributes, const uint32_t *pixels, const uint16_t *size,
                   uint32_t format, uint32_t flag)
{
    (void)attributes; (void)pixels; (void)size; (void)format; (void)flag;
    return 0;
}
void check_show(void *node, uint32_t visible) { (void)node; (void)visible; }
void check_destroy(void *node) { (void)node; }
int check_lock(void) { return 0; }
int check_unlock(void) { return 0; }
void check_sub_data(uint32_t handle, const void *pixels, int32_t row_bytes, uint32_t format, int32_t x,
                    int32_t y, int32_t width, int32_t height)
{
    (void)handle; (void)pixels; (void)row_bytes; (void)format; (void)x; (void)y; (void)width; (void)height;
}
int check_property_get(uint32_t property, void *value) { (void)property; (void)value; return -1; }
void check_mode_size(uint32_t mode, uint32_t kind, uint32_t *width, uint32_t *height)
{
    (void)mode; (void)kind; (void)width; (void)height;
}

static int expect(const char *name, int condition)
{
    if (!condition)
        printf("FAIL %s\n", name);
    return condition;
}

/* Long after anything of stock's slept. */
static void rest(void)
{
    now_ms += 1000;
    (void)FM_StockDisplayXp5_stockWaits();
    check_busy = check_redraw = check_update_active = 0;
    check_open_count = 1;
    update_end_holds = 0;
}

static int answers(void)
{
    int ok = 1, before;
    rest();
    flushes = flushes_without_semaphore = flushes_while_busy = flushed_with_redraw = 0;
    takes = gives = take_waited = wrong_semaphore = delays = 0;

    ok &= expect("stock free: it asks", FM_StockDisplay_imagesComposeIfFree() == 1 && flushes == 1);
    ok &= expect("with the redraw word set", flushed_with_redraw == 1);
    ok &= expect("under the semaphore of stock's update end, taken without a wait and given back",
                 takes == 1 && gives == 1 && !take_waited && !wrong_semaphore && !semaphore_held &&
                 !flushes_without_semaphore);

    /* The composition it asked for is under way. */
    before = flushes;
    ok &= expect("a composition under way: not now",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && flushes == before);
    ok &= expect("without a wait and with the semaphore given back",
                 delays == 0 && !semaphore_held && takes == 2 && gives == 2 && !take_waited);
    ok &= expect("and without a redraw request left behind for stock", check_redraw == 0);
    check_busy = 0;

    /* Stock's update end holds its semaphore: the part stays out. */
    update_end_holds = 1;
    ok &= expect("stock's update end under way: not now",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && flushes == before && delays == 0);
    ok &= expect("its semaphore is not given by the part", gives == 2 && !wrong_semaphore);
    update_end_holds = 0;

    /* Inside a display update its end asks. */
    check_update_active = 1;
    takes = 0;
    ok &= expect("inside a display update: not now, the end asks with the redraw word",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && check_redraw == 1 && takes == 0);
    check_update_active = 0;
    check_redraw = 0;

    /* A task of stock's went to sleep waiting: nothing is asked until its
     * sleep of three ticks and the look after it are over, although the
     * flag is clear all the time. The mod looks once a tick. */
    ++FM_StockDisplayXp5_busyWaits;
    takes = 0;
    ok &= expect("stock asleep in a wait: not now",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && flushes == before && takes == 0);
    now_ms += 10;
    ok &= expect("nor a tick later", FM_StockDisplay_imagesComposeIfFree() == 0);
    now_ms += 10;
    ok &= expect("nor two", FM_StockDisplay_imagesComposeIfFree() == 0);
    now_ms += 10;
    ok &= expect("nor in the tick its sleep ends, in which the mod runs first",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && flushes == before);
    /* Stock's task found the flag set at its look and sleeps again; the
     * mod notices at its next look. */
    ++FM_StockDisplayXp5_busyWaits;
    now_ms += 10;
    ok &= expect("a second sleep is waited out the same way",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && flushes == before);
    now_ms += 30;
    ok &= expect("until its look", FM_StockDisplay_imagesComposeIfFree() == 0 && flushes == before);
    now_ms += 10;
    ok &= expect("one tick after it: it asks",
                 FM_StockDisplay_imagesComposeIfFree() == 1 && flushes == before + 1);
    ok &= expect("with nothing asked in between", takes == 1 && gives == 3);
    check_busy = 0;

    /* Stock ended its display (power off): never again. */
    check_open_count = 0;
    before = flushes;
    ok &= expect("stock's display ended: never",
                 FM_StockDisplay_imagesComposeIfFree() == 0 && FM_StockDisplay_imagesComposeIfFree() == 0 &&
                 flushes == before && check_redraw == 0 && !semaphore_held);
    check_open_count = 1;
    ok &= expect("no flush ever ran without the semaphore or over a composition",
                 !flushes_without_semaphore && !flushes_while_busy && delays == 0);
    return ok;
}

/* One tick of the kernel after the other. A composition asked for at tick
 * t is done at tick t + `takes_ticks` (its completion clears the flag
 * before any task runs). In each tick the UI task runs first: the mod
 * looks once. Then stock's task: at tick `arrives` it wants the flag
 * clear, looks, and while it finds it set sleeps three ticks through the
 * counting thunk. Returns the ticks from its arrival until it got
 * through, or -1 when it had not after `ticks`; *frames: compositions the
 * mod asked for after that. */
static int model(int polite, int takes_ticks, int arrives, int ticks, int *frames)
{
    int tick, done_at = -1, wake = arrives, through = -1;
    rest();
    *frames = 0;
    for (tick = 0; tick < ticks; ++tick) {
        now_ms += 10;
        if (check_busy && tick == done_at)
            check_busy = 0;
        /* The UI task. */
        if (polite ? FM_StockDisplay_imagesComposeIfFree() : (!check_busy && (check_flush(0), 1))) {
            done_at = tick + takes_ticks;
            *frames += through >= 0;
        }
        /* Stock's task. */
        if (through < 0 && tick == wake) {
            if (check_busy) {
                ++FM_StockDisplayXp5_busyWaits;
                wake = tick + 3;
            } else {
                through = tick - arrives;
            }
        }
    }
    return through;
}

static int fairness(void)
{
    int ok = 1, takes_ticks, arrives, frames;
    for (takes_ticks = 1; takes_ticks <= 9; ++takes_ticks) {
        for (arrives = 20; arrives < 20 + 3 * takes_ticks + 3; ++arrives) {
            const int polite = model(1, takes_ticks, arrives, 400, &frames);
            /* At most the rest of the composition under way and one sleep. */
            if (polite < 0 || polite > takes_ticks + 3 || frames < 300 / (takes_ticks + 6)) {
                printf("FAIL a composition of %d ticks, stock arriving at tick %d: through after %d, "
                       "%d frames after\n", takes_ticks, arrives, polite, frames);
                ok = 0;
            }
        }
    }
    /* What the third camera test did: the mod asks in the tick the flag
     * clears, before stock's task has looked. With a composition of a
     * whole number of sleeps stock never gets through. */
    ok &= expect("a mod that asks whenever the flag is clear holds stock up for good",
                 model(0, 3, 21, 3000, &frames) < 0 && model(0, 6, 22, 3000, &frames) < 0);
    ok &= expect("where the rule lets stock through at its next look",
                 model(1, 3, 21, 3000, &frames) >= 0 && model(1, 3, 21, 3000, &frames) <= 6 &&
                 model(1, 6, 22, 3000, &frames) >= 0 && model(1, 6, 22, 3000, &frames) <= 9);
    return ok;
}

int main(void)
{
    int ok = 1;
    ok &= answers();
    ok &= fairness();
    return ok ? 0 : 1;
}
