/* Stock's messages between its own tasks.
 *
 * Every stock task has a mailbox with a fixed number of message blocks. A send
 * that finds no free block fails at once and the message is gone. Stock's UI
 * marks a request as outstanding before it sends it, never sends it again, and
 * takes no dial, shutter or display key while the mark is set: one lost
 * request leaves the camera without controls.
 *
 * A body's provider hooks the one place where a send takes its block. The
 * body's target says which sends may wait; every other send, and every send
 * that finds a block, is stock's. */
#ifndef FM_STOCK_MESSAGES_H
#define FM_STOCK_MESSAGES_H

#include <stdbool.h>

/* The longest one of those sends waits for a block, in milliseconds. */
#define FM_STOCK_MESSAGES_WAIT_MS 2000

/* True when this body's requests wait for a block. */
bool FM_StockMessages_requestsWait(void);

/* False while the task those requests go to is behind: less than two thirds of its mailbox's blocks
 * are free. Work that can be done later should then sleep, so that this task gets its turn. */
bool FM_StockMessages_receiverKeepsUp(void);

/* True while that mailbox is nearly empty: at most an eighth of its blocks in use. */
bool FM_StockMessages_receiverIdle(void);

#endif
