/* The driver and the borrower never have the heap together, whichever comes
 * first, and neither is left waiting. */
#include "fm_wifi_heap.h"
#include <assert.h>

/* The heap both use: X70 1.10's sizes (README.md). */
enum { HEAP = 1572864, STOCK = 207128, DRIVER = 580000, PIXELS = 691208, REST = 66000 };
static int used = STOCK, scanning, pixels, wanted, freed, left, pauses, stuck, stopping;

static void allocate(int bytes) { used += bytes; assert(used <= HEAP); }

static void scan(void)
{
    if (scanning || !FM_WifiHeap_take()) return;
    if (!pixels) allocate(pixels = PIXELS);
    allocate(REST);
    scanning = 1;
}

/* Its pixels stay: the driver must fit beside them. */
static void stop_scan(void)
{
    if (!scanning) return;
    used -= REST;
    scanning = 0;
    FM_WifiHeap_give();
}

struct FM_WifiHeapState FM_WifiHeap_state;

/* The event library's dispatch, without a linked table. */
#define TABLE(event) const FM_Subscriber __start_fm_ev_##event[1], __stop_fm_ev_##event[1]
TABLE(FM_WifiHeapWanted);
TABLE(FM_WifiHeapFree);
TABLE(FM_WifiHeapLeft);

void FM_Event_dispatchState(const FM_Subscriber *first, const FM_Subscriber *end)
{
    (void)end;
    if (first == __start_fm_ev_FM_WifiHeapWanted) ++wanted;
    if (first == __start_fm_ev_FM_WifiHeapLeft) ++left;
    if (first == __start_fm_ev_FM_WifiHeapFree) { ++freed; scan(); }
}

/* The scanner's worker finishes its frame before it lets go. */
int FM_WifiHeap_pause(void)
{
    if (stopping) return 0;
    assert(FM_WifiHeap_driverOn());
    scan();                     /* no new turn while the driver waits */
    if (++pauses == 3 && !stuck) stop_scan();
    if (pauses == 9) stopping = 1;
    return 1;
}

int main(void)
{
    /* The scanner first: the driver waits for it, then it waits for the driver. */
    scan();
    assert(scanning);
    assert(FM_WifiHeap_begin());
    assert(!scanning && pauses == 3 && wanted == 3);
    allocate(DRIVER);
    scan();
    assert(!scanning && !FM_WifiHeap_take());
    used -= DRIVER;
    FM_WifiHeap_end();
    assert(freed == 1 && scanning);

    /* The driver first, with no scanner: it does not wait. */
    stop_scan();
    assert(FM_WifiHeap_begin());
    assert(pauses == 3 && wanted == 3);
    allocate(DRIVER);
    used -= DRIVER;
    FM_WifiHeap_end();
    assert(freed == 2 && scanning && !FM_WifiHeap_driverOn());

    /* A scanner that never lets go: the driver never starts beside it. */
    stuck = 1;
    assert(!FM_WifiHeap_begin());
    assert(scanning && stopping && !FM_WifiHeap_driverOn());

    /* Wi-Fi that starts by itself asks first. */
    assert(!FM_WifiHeap_wanted());
    FM_WifiHeap_want(1);
    assert(FM_WifiHeap_wanted());
    FM_WifiHeap_want(0);
    assert(!FM_WifiHeap_wanted() && left == 1);
    FM_WifiHeap_want(0);
    assert(left == 1);
    return 0;
}
