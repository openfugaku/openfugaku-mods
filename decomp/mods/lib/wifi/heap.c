#include "fm_wifi_heap.h"

FM_NOTICE_EVENT_DEFINE(FM_WifiHeapWanted);
FM_NOTICE_EVENT_DEFINE(FM_WifiHeapFree);
FM_NOTICE_EVENT_DEFINE(FM_WifiHeapLeft);

/* Each side writes its own word, then reads the other's. With a full barrier
 * between the two, at least one of them sees the other. */
#define state FM_WifiHeap_state

void FM_WifiHeap_want(int on)
{
    if (__sync_lock_test_and_set(&state.wanted, on != 0) && !on) FM_WifiHeapLeft_emit();
}

int FM_WifiHeap_wanted(void)
{
    return state.wanted;
}

int FM_WifiHeap_take(void)
{
    state.borrower = 1;
    __sync_synchronize();
    if (!state.driver) return 1;
    FM_WifiHeap_give();
    return 0;
}

void FM_WifiHeap_give(void)
{
    __sync_synchronize();
    state.borrower = 0;
}

int FM_WifiHeap_driverOn(void)
{
    return state.driver;
}

int FM_WifiHeap_begin(void)
{
    state.driver = 1;
    __sync_synchronize();
    while (state.borrower) {
        FM_WifiHeapWanted_emit();
        if (!FM_WifiHeap_pause()) {
            state.driver = 0;
            return 0;
        }
    }
    __sync_synchronize();
    return 1;
}

void FM_WifiHeap_end(void)
{
    __sync_synchronize();
    state.driver = 0;
    __sync_synchronize();
    FM_WifiHeapFree_emit();
}
