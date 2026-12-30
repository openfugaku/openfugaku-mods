/* Host stand-in for the stock calls a task start makes, as every linking body's ledger names them. */
#pragma once
#include <stdint.h>
int stock_task_create(int id, const void *descriptor);
int stock_task_set_cores(int id, unsigned int mask);
int stock_task_queue_create(int id, const int *shape);
int stock_task_queue_delete(int id);
int stock_task_start(int id);
void *stock_task_object(int id);
void stock_task_delete_object(void *task);
uint32_t tx_thread_terminate(void *thread);
