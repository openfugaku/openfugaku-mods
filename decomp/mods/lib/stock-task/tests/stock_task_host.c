/* Which stock calls x70_stock_task_start makes, in order. */
#include <assert.h>
#include <string.h>
#include "api.h"

int x70_stock_task_start(void (*entry)(unsigned long long), unsigned long long argument,
                         void *stack, unsigned int stack_bytes, unsigned int priority);

static char calls[64];
static void note(const char *call) { strcat(calls, call); }

void *stock_task_object(int id) { (void)id; return 0; }
void stock_task_delete_object(void *task) { (void)task; }
uint32_t tx_thread_terminate(void *thread) { (void)thread; return 0; }
int stock_task_create(int id, const void *descriptor) { (void)descriptor; note("create "); return id == 2 ? -41 : 0; }
int stock_task_set_cores(int id, unsigned int mask) { (void)id; assert(mask == 1u); note("cores "); return 0; }
int stock_task_queue_create(int id, const int *shape) { (void)id; assert(shape[0] == 16 && shape[1] == 32); note("queue "); return 0; }
int stock_task_queue_delete(int id) { (void)id; note("delete "); return 0; }
int stock_task_start(int id) { (void)id; note("start "); return 0; }

static void entry(unsigned long long argument) { (void)argument; }

int main(void)
{
    static char stack[512];
    /* Id 2 is taken, so the task gets id 3. */
    assert(x70_stock_task_start(entry, 0, stack, sizeof stack, 6) == 3);
    assert(!strcmp(calls, "create create cores queue start "));
    return 0;
}
