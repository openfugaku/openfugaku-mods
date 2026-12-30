/* Stock's Wi-Fi driver takes its buffers from stock's C heap when it starts,
 * and does not check that it got them (README.md). A mod that borrows so much
 * of that heap that both do not fit takes its turn here: the driver has the
 * heap while it runs, the borrower only while the driver is off. */
#ifndef FM_WIFI_HEAP_H
#define FM_WIFI_HEAP_H
#include "fm_event.h"

/* The driver is about to start and waits: give the memory back. Repeated
 * until FM_WifiHeap_give. */
FM_NOTICE_EVENT(FM_WifiHeapWanted, FM_EVENT_TASK, "network task", FM_EVENT_MAY_SCHEDULE, 0);
/* The driver has returned its memory. */
FM_NOTICE_EVENT(FM_WifiHeapFree, FM_EVENT_TASK, "network task", FM_EVENT_MAY_SCHEDULE, 0);

/* The borrower's feature was turned off: Wi-Fi that starts by itself may. */
FM_NOTICE_EVENT(FM_WifiHeapLeft, FM_EVENT_TASK, "borrower's task", FM_EVENT_MAY_SCHEDULE, 0);

/* The borrower's feature is on (1) or off (0), whether it has the memory now
 * or not. Wi-Fi the user did not ask for stays off while it is on. */
void FM_WifiHeap_want(int on);
int FM_WifiHeap_wanted(void);

/* For the one borrower. Take before the first allocation: 0 while the driver
 * runs or is starting; FM_WifiHeapFree says when to try again. Give after
 * the last free. Taking twice is taking once. */
int FM_WifiHeap_take(void);
void FM_WifiHeap_give(void);
/* Whether the driver runs or waits to start. */
int FM_WifiHeap_driverOn(void);

/* For the platform part, around stock's driver start and stop. begin returns
 * 1 once the borrower has given its memory back. 0 means that the mods are
 * shutting down: the driver must not start, and end is not due. */
int FM_WifiHeap_begin(void);
void FM_WifiHeap_end(void);
/* Provided by the platform part, in memory that every core sees alike. */
struct FM_WifiHeapState {
    volatile int driver, borrower, wanted;
};
extern struct FM_WifiHeapState FM_WifiHeap_state;
/* Provided by the platform part: let other tasks run for a while. 0 when the
 * mods are shutting down. */
int FM_WifiHeap_pause(void);
#endif
