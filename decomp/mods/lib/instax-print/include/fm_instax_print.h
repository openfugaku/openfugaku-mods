#ifndef FM_INSTAX_PRINT_H
#define FM_INSTAX_PRINT_H
#include "fm_event.h"

/* An SP-3 is about to receive a print. A handler sets `*square` to send its
 * own 800 x 800 RGB picture instead of stock's 480 x 640 JPEG. Other printers
 * are stock's and raise nothing. */
struct FM_InstaxPrintToSp3 {
    int *square;
};
FM_EVENT(FM_InstaxPrintToSp3, FM_EVENT_TASK, "stock's print step", FM_EVENT_MAY_BLOCK, 0);

#endif
