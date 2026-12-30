#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "fm_xlut_slots.h"
#include "fm_xlut.h"
#include "fm_cardio_events.h"
#include "x70_lifetime.h"

static void (*callback)(void);
static bool stock_task, occupied, dma;
static void *heap;
static struct FM_CardioJob *io;

int x70_timer_start(struct x70_timer *timer, unsigned int kind, unsigned int delay, void (*run)(void))
{
    assert(timer && kind == X70_TIMER_ONESHOT && delay && !callback);
    callback = run;
    return 0;
}

void *x70_malloc(unsigned int bytes)
{
    assert(stock_task && !heap && bytes < 45000);
    return heap = malloc(bytes);
}

void x70_free(void *block)
{
    assert(stock_task && block == heap && !dma && !io);
    free(block);
    heap = NULL;
}

int FM_Cardio_busy(void) { return occupied; }
int FM_Cardio_transferPending(void) { return dma; }

int FM_Cardio_read(struct FM_CardioJob *job, const char *folder, const char *name, char *data, int size)
{
    assert(stock_task);
    if (occupied)
        return -1;
    assert(!io && !dma && !strcmp(folder, "FUJIMOD\\LUTS") && size > FM_XLUT_FILE_BYTES + 1);
    assert((uintptr_t)data % 64 == 0 && size % 64 == 0);
    assert(!strncmp(name, "LUT", 3) && name[3] >= '1' && name[3] <= '7' && !strcmp(name + 4, ".BIN"));
    io = job;
    io->state = FM_CARDIO_BUSY;
    io->buffer = data;
    memset(data, 0, size);
    memcpy(data, "XLUT", 4);
    data[4] = 1;
    data[6] = FM_XLUT_GRID;
    data[8] = FM_XLUT_NODES & 255;
    data[9] = FM_XLUT_NODES >> 8;
    data[16] = name[3];
    return 0;
}

static void tick(void)
{
    void (*run)(void) = callback;
    assert(run);
    callback = NULL;
    stock_task = true;
    run();
    stock_task = false;
}

static void notify(struct FM_CardioJob *job)
{
#ifdef __APPLE__
    extern const FM_Subscriber start[] __asm__("section$start$__DATA$__x70_ev");
#else
    const FM_Subscriber *start = __start_fm_ev_FM_CardJobCompleted;
#endif
    struct FM_CardJobCompleted event = {job, job ? job->state : 0, 0, 0};
    ((void (*)(const void *))start->handler)(&event);
}

static void finish(int length)
{
    assert(io);
    io->length = length;
    io->state = length < 0 ? FM_CARDIO_FAILED : FM_CARDIO_DONE;
    notify(io);
    io = NULL;
    tick();
}

int main(void)
{
    FM_Xlut_select(0);
    assert(!heap && !callback && !FM_Xlut_acquire(0));
    /* Cancel before the queued update, without allocating. */
    FM_Xlut_select(1);
    FM_Xlut_select(0);
    tick();
    assert(!heap && !callback && !io);

    occupied = true;
    FM_Xlut_select(1);
    FM_Xlut_select(2);
    tick();
    assert(!io && !callback);
    occupied = false;
    notify(NULL);
    tick();
    assert(io && io->buffer[16] == '2');
    FM_Xlut_select(3);
    tick();
    assert(!FM_Xlut_acquire(2) && !FM_Xlut_acquire(3));
    finish(FM_XLUT_FILE_BYTES);
    assert(io && io->buffer[16] == '3');
    finish(FM_XLUT_FILE_BYTES);
    const struct FM_Xlut *look = FM_Xlut_acquire(3);
    assert(look && look->title[0] == '3' && !FM_Xlut_acquire(3));
    FM_Xlut_select(4);
    tick();
    assert(!io && look->title[0] == '3');
    FM_Xlut_release(3);
    tick();
    assert(!FM_Xlut_available(3));
    finish(FM_XLUT_FILE_BYTES + 1);
    assert(!heap && !FM_Xlut_available(4));
    FM_Xlut_select(5);
    tick();
    io->buffer[12]++;
    finish(FM_XLUT_FILE_BYTES);
    assert(!heap && !FM_Xlut_available(5));
    FM_Xlut_select(6);
    tick();
    dma = true;
    finish(-1);
    assert(heap && !FM_Xlut_available(6));
    dma = false;
    notify(NULL);
    tick();
    assert(!heap);
    FM_Xlut_select(7);
    tick();
    finish(FM_XLUT_FILE_BYTES);
    assert(FM_Xlut_available(7));
    FM_Xlut_select(0);
    tick();
    assert(!heap && !io && !callback && !FM_Xlut_available(7));
    return 0;
}
