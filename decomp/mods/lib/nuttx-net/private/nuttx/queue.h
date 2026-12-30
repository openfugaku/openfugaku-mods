/* Intrusive singly and doubly linked queues used by the DNS client. */
#ifndef NUTTX_NET_NUTTX_QUEUE_H
#define NUTTX_NET_NUTTX_QUEUE_H

#include <nuttx/config.h>

struct sq_entry_s
{
  FAR struct sq_entry_s *flink;
};
typedef struct sq_entry_s sq_entry_t;

struct sq_queue_s
{
  FAR sq_entry_t *head;
  FAR sq_entry_t *tail;
};
typedef struct sq_queue_s sq_queue_t;

#define SQ_INITIALIZER { NULL, NULL }

struct dq_entry_s
{
  FAR struct dq_entry_s *flink;
  FAR struct dq_entry_s *blink;
};
typedef struct dq_entry_s dq_entry_t;

struct dq_queue_s
{
  FAR dq_entry_t *head;
  FAR dq_entry_t *tail;
};
typedef struct dq_queue_s dq_queue_t;

#define DQ_INITIALIZER { NULL, NULL }

static inline void sq_init(FAR sq_queue_t *queue)
{
  queue->head = queue->tail = NULL;
}

static inline FAR sq_entry_t *sq_peek(FAR sq_queue_t *queue)
{
  return queue->head;
}

static inline FAR sq_entry_t *sq_next(FAR sq_entry_t *entry)
{
  return entry->flink;
}

static inline void sq_addlast(FAR sq_entry_t *entry, FAR sq_queue_t *queue)
{
  entry->flink = NULL;
  if (queue->tail != NULL)
    {
      queue->tail->flink = entry;
    }
  else
    {
      queue->head = entry;
    }

  queue->tail = entry;
}

static inline void sq_rem(FAR sq_entry_t *entry, FAR sq_queue_t *queue)
{
  FAR sq_entry_t *previous = NULL;
  FAR sq_entry_t *current = queue->head;

  while (current != NULL && current != entry)
    {
      previous = current;
      current = current->flink;
    }

  if (current == NULL)
    {
      return;
    }

  if (previous != NULL)
    {
      previous->flink = entry->flink;
    }
  else
    {
      queue->head = entry->flink;
    }

  if (queue->tail == entry)
    {
      queue->tail = previous;
    }
}

static inline void dq_init(FAR dq_queue_t *queue)
{
  queue->head = queue->tail = NULL;
}

static inline FAR dq_entry_t *dq_peek(FAR dq_queue_t *queue)
{
  return queue->head;
}

static inline FAR dq_entry_t *dq_next(FAR dq_entry_t *entry)
{
  return entry->flink;
}

static inline void dq_addlast(FAR dq_entry_t *entry, FAR dq_queue_t *queue)
{
  entry->flink = NULL;
  entry->blink = queue->tail;
  if (queue->tail != NULL)
    {
      queue->tail->flink = entry;
    }
  else
    {
      queue->head = entry;
    }

  queue->tail = entry;
}

static inline void dq_rem(FAR dq_entry_t *entry, FAR dq_queue_t *queue)
{
  if (entry->blink != NULL)
    {
      entry->blink->flink = entry->flink;
    }
  else
    {
      queue->head = entry->flink;
    }

  if (entry->flink != NULL)
    {
      entry->flink->blink = entry->blink;
    }
  else
    {
      queue->tail = entry->blink;
    }
}

#endif /* NUTTX_NET_NUTTX_QUEUE_H */
