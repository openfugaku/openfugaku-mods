/* X-Processor 4 provider of lib/stock-messages.
 *
 * Stock's message send copies a message into a block of the mailbox's pool.
 * Called from a task it takes the block with message_block_get, which answers
 * -50 at once when the pool is empty; called from an interrupt it takes it
 * with another kernel call, which this file never sees. The one call hooked
 * is the task's.
 *
 * The first try is always stock's. Only after a -50, and only for a sender
 * and mailbox the target lists, the task sleeps in message_block_get_timed:
 * the kernel hands it the next block that comes back, or wakes it after the
 * time. The kernel puts a task to sleep without looking at the pool again, so
 * a block that came back in between is missed until the next one: hence one
 * more try at the end.
 *
 * A mailbox whose task is stuck would hold the sender for the full time at
 * every message. So after one wait that got no block the next sends fail at
 * once, as stock's do, until a send finds a block again.
 *
 * A task that waits does not empty its own mailbox. Stock's exposure task
 * sends to the recorder about 80 times a second and tells the UI about every
 * send that failed, so 0.6 s of waiting would fill the UI's mailbox too and
 * the recorder's next answer would be the message that is lost. So while a
 * request waits, the task that was last refused by the full mailbox gets no
 * block of the waiting task's mailbox either: its reports are dropped, as
 * stock drops them once that mailbox is full. */
#include "x70mod.h"
#include "../include/fm_stock_messages.h"
#include "stock_messages_xp4_target.generated.h"

enum { NO_FREE_BLOCK = -50, NOBODY = 0xff /* no task has this number */ };

extern const char message_block_get_call[];       /* the one bl of it in stock's message send */
extern int message_block_get(unsigned int mailbox, void **block);
extern int message_block_get_timed(unsigned int mailbox, void **block, int milliseconds);
extern unsigned int dispatch_current_task(void);
/* The kernel's fixed-size block pools, one per mailbox, mailbox 1's first. */
struct block_pool { unsigned int id; const char *name; unsigned int available, total; };
extern const volatile struct block_pool *const volatile message_block_pools[];

/* Pairs: the sending task and the mailbox. A task's number is also its own mailbox's. */
static const unsigned int *const waits = STOCK_MESSAGES_XP4_STOCK_MESSAGE_WAITS;
#define PAIRS (STOCK_MESSAGES_XP4_STOCK_MESSAGE_WAITS_COUNT / 2u)
_Static_assert(STOCK_MESSAGES_XP4_STOCK_MESSAGE_WAITS_COUNT % 2u == 0, "stock_message_waits holds sender and mailbox pairs");

/* Of each pair: whether the last wait got no block, whether its sender waits now (both written by the sender only),
 * and the last other task its mailbox had no block for during that wait. */
static volatile unsigned char gave_up[PAIRS], waiting[PAIRS], refused[PAIRS];

static int wait_for_block(unsigned int pair, unsigned int mailbox, void **block)
{
    int result;
    refused[pair] = NOBODY;
    waiting[pair] = 1;
    result = message_block_get_timed(mailbox, block, FM_STOCK_MESSAGES_WAIT_MS);
    waiting[pair] = 0;
    return result ? message_block_get(mailbox, block) : 0;
}

static int block_get(unsigned int mailbox, void **block)
{
    int result;
    unsigned int pair;
    for (pair = 0; pair < PAIRS; pair++)
        if (waits[2 * pair] == mailbox && waiting[pair] && dispatch_current_task() == refused[pair]) return NO_FREE_BLOCK;
    result = message_block_get(mailbox, block);
    for (pair = 0; pair < PAIRS && waits[2 * pair + 1] != mailbox; pair++) {}
    if (pair == PAIRS || (result != NO_FREE_BLOCK && !gave_up[pair])) return result;
    if (dispatch_current_task() != waits[2 * pair]) {
        if (result == NO_FREE_BLOCK && waiting[pair]) refused[pair] = (unsigned char)dispatch_current_task();
        return result;
    }
    if (result == NO_FREE_BLOCK && !gave_up[pair]) result = wait_for_block(pair, mailbox, block);
    gave_up[pair] = result != 0;
    return result;
}
FM_HOOK_BL(message_block_get_call, block_get);

bool FM_StockMessages_requestsWait(void)
{
    return true;
}

/* Whether at least `part` of `whole` of the blocks are free in every mailbox those requests go to. */
static bool blocks_free(unsigned int part, unsigned int whole)
{
    unsigned int pair;
    for (pair = 0; pair < PAIRS; pair++) {
        const volatile struct block_pool *pool = message_block_pools[waits[2 * pair + 1] - 1u];
        if (pool && pool->available * whole < pool->total * part) return false;
    }
    return true;
}

bool FM_StockMessages_receiverKeepsUp(void)
{
    return blocks_free(2, 3);
}

bool FM_StockMessages_receiverIdle(void)
{
    return blocks_free(7, 8);
}
