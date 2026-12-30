/* Host stand-in for the body's api.h: the stock timer and ThreadX calls
 * arch/aarch64/timer.c makes, with the ledger signatures; timer_check.c
 * implements them. */
#include <stdint.h>

int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle);
int32_t timer_delete_impl(uint32_t handle);
uint32_t tx_queue_create_checked(void *queue, const char *name, uint32_t message_words, void *area,
                                 uint32_t area_bytes, uint32_t control_bytes);
uint32_t tx_queue_send(void *queue, void *message, uint32_t wait);
uint32_t tx_queue_receive(void *queue, void *destination, uint32_t wait);
uint32_t tx_queue_delete(void *queue);
uint32_t tx_thread_create(void *thread, const char *name, void (*entry)(uint32_t), uint32_t input, void *stack,
                          uint32_t stack_size, uint32_t priority, uint32_t preempt_threshold, uint32_t time_slice,
                          uint32_t auto_start);
uint32_t tx_thread_terminate(void *thread);
uint32_t tx_thread_delete(void *thread);
