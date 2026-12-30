/* The rules of xp4/wait.c against a kernel with one pool: who waits, for how
 * long at most, and what a send that may not wait still gets. */
#include <assert.h>
#include <stdio.h>
#include "fm_stock_messages.h"

enum { UI = 1, RECORDER = 7, EXPOSURE = 20, OTHER = 60, NO_BLOCK = -50, BAD_CONTEXT = -25 };

extern int (*const test_hook_message_block_get_call)(unsigned int mailbox, void **block);

static unsigned int task, tries, waits, asked, waited_ms;
static int free_blocks, comes_back, timed_error;   /* comes_back: a block is given back during the wait; 2: just after it was queued for */
static char storage;
/* The kernel's pools as wait.c reads them, by mailbox number minus 1: id, name, free blocks, blocks. */
static struct { unsigned int id; const char *name; unsigned int available, total; } recorder_pool = {0, 0, 48, 48},
    full_pool = {0, 0, 0, 48};
const void *message_block_pools[] = {&full_pool, &full_pool, &full_pool, &full_pool, &full_pool, &full_pool,
                                     &recorder_pool, &full_pool};
static void (*during)(void);       /* what other tasks do while a send waits */

int message_block_get(unsigned int mailbox, void **block)
{
    tries++;
    asked = mailbox;
    if (free_blocks < 0) return free_blocks;
    if (!free_blocks) return NO_BLOCK;
    free_blocks--;
    *block = &storage;
    return 0;
}

int message_block_get_timed(unsigned int mailbox, void **block, int milliseconds)
{
    waits++;
    asked = mailbox;
    if (during) during();
    waited_ms += (unsigned int)milliseconds;
    if (timed_error) return timed_error;
    if (comes_back == 2) { free_blocks = 1; return NO_BLOCK; }
    if (!comes_back) return NO_BLOCK;
    *block = &storage;
    return 0;
}

unsigned int dispatch_current_task(void) { return task; }

static int as_other(unsigned int from, unsigned int mailbox, int room)
{
    void *block;
    int result, had = free_blocks;
    unsigned int me = task;
    task = from;
    free_blocks = room;
    result = test_hook_message_block_get_call(mailbox, &block);
    task = me;
    free_blocks = had;
    return result;
}

/* The UI waits for the recorder. The exposure task is refused there and may not fill the UI's mailbox with its reports;
 * the recorder's answers and everybody else's messages get their blocks. */
static void others(void)
{
    assert(as_other(0, UI, 1) == 0);        /* nobody was refused yet, and task 0 is somebody */
    assert(as_other(EXPOSURE, UI, 1) == 0);
    assert(as_other(EXPOSURE, RECORDER, 0) == NO_BLOCK);
    assert(as_other(EXPOSURE, UI, 1) == NO_BLOCK);
    assert(as_other(EXPOSURE, OTHER, 1) == 0);
    assert(as_other(RECORDER, UI, 1) == 0);
    assert(as_other(OTHER, UI, 1) == 0);
}

static int send(unsigned int from, unsigned int mailbox, void **block)
{
    task = from;
    tries = waits = asked = waited_ms = 0;
    *block = 0;
    return test_hook_message_block_get_call(mailbox, block);
}

int main(void)
{
    void *block;
    assert(FM_StockMessages_requestsWait());

    /* A free block: one stock call and nothing else, for everybody. */
    free_blocks = 2;
    assert(send(UI, RECORDER, &block) == 0 && block == &storage && tries == 1 && !waits && asked == RECORDER);
    assert(send(OTHER, OTHER, &block) == 0 && tries == 1 && !waits);

    /* An empty pool: only the UI's request to the recorder waits. */
    free_blocks = 0;
    comes_back = 1;
    assert(send(OTHER, RECORDER, &block) == NO_BLOCK && tries == 1 && !waits && !block);
    assert(send(UI, OTHER, &block) == NO_BLOCK && tries == 1 && !waits);
    assert(send(RECORDER, UI, &block) == NO_BLOCK && tries == 1 && !waits);
    assert(send(UI, RECORDER, &block) == 0 && block == &storage && tries == 1 && waits == 1);
    assert(waited_ms == FM_STOCK_MESSAGES_WAIT_MS && asked == RECORDER);

    /* The block came back between the first try and the sleep: the last try finds it. */
    comes_back = 2;
    assert(send(UI, RECORDER, &block) == 0 && block == &storage && tries == 2 && waits == 1);

    /* Another error of the first try is stock's answer; nobody sleeps. */
    free_blocks = BAD_CONTEXT;
    assert(send(UI, RECORDER, &block) == BAD_CONTEXT && tries == 1 && !waits);

    /* The kernel refuses to put the task to sleep: stock's "no block" stays the answer. */
    free_blocks = 0;
    comes_back = 0;
    timed_error = BAD_CONTEXT;
    assert(send(UI, RECORDER, &block) == NO_BLOCK && tries == 2 && waits == 1);
    timed_error = 0;
    free_blocks = 1;
    assert(send(UI, RECORDER, &block) == 0 && !waits);

    /* A recorder that is stuck: one full wait, then stock's error at once for every further request ... */
    free_blocks = 0;
    assert(send(UI, RECORDER, &block) == NO_BLOCK && waits == 1 && waited_ms == FM_STOCK_MESSAGES_WAIT_MS && !block);
    for (int i = 0; i < 5; i++) assert(send(UI, RECORDER, &block) == NO_BLOCK && tries == 1 && !waits);
    /* ... until a request finds a block again. Another task's block does not count. */
    free_blocks = 1;
    assert(send(OTHER, RECORDER, &block) == 0);
    assert(send(UI, RECORDER, &block) == NO_BLOCK && !waits);
    free_blocks = 1;
    assert(send(UI, RECORDER, &block) == 0 && tries == 1 && !waits);
    assert(send(UI, RECORDER, &block) == NO_BLOCK && waits == 1);

    /* What the other tasks may send while a request waits, and that nothing of it stays afterwards. */
    free_blocks = 1;
    assert(send(UI, RECORDER, &block) == 0);
    comes_back = 1;
    during = others;
    assert(send(UI, RECORDER, &block) == 0 && block == &storage);
    during = 0;
    free_blocks = 1;
    assert(send(EXPOSURE, UI, &block) == 0);
    free_blocks = 0;
    assert(send(EXPOSURE, RECORDER, &block) == NO_BLOCK);
    free_blocks = 1;
    assert(send(EXPOSURE, UI, &block) == 0);

    /* The recorder is behind once more than a third of its own mailbox is taken; no other mailbox counts. */
    assert(FM_StockMessages_receiverKeepsUp());
    recorder_pool.available = 42;
    assert(FM_StockMessages_receiverIdle());
    recorder_pool.available = 41;
    assert(!FM_StockMessages_receiverIdle() && FM_StockMessages_receiverKeepsUp());
    recorder_pool.available = 32;
    assert(FM_StockMessages_receiverKeepsUp());
    recorder_pool.available = 31;
    assert(!FM_StockMessages_receiverKeepsUp());
    message_block_pools[RECORDER - 1] = 0;      /* no such mailbox yet */
    assert(FM_StockMessages_receiverKeepsUp());

    puts("stock messages: all checks passed");
    return 0;
}
