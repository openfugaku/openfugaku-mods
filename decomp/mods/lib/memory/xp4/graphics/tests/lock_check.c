/* Host check of lib/arena under graphics-pool's cross-core spin lock: four threads
 * allocate and release in one arena; everything is freed at the end. */
#include <stdint.h>
#include <stdio.h>

#include <pthread.h>

#include "fm_arena.h"
#include "arena_lock.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static struct fm_arena shared;
static struct fm_arena_lock shared_lock;
static unsigned char shared_buffer[256 * 1024] __attribute__((aligned(16)));
static int thread_failed;

static void *worker(void *seed)
{
    unsigned int state = (unsigned int)(uintptr_t)seed * 2654435761u + 1;
    unsigned char *held[8] = {0};
    int round, slot;
    for (round = 0; round < 20000; round++) {
        state = state * 1664525u + 1013904223u;
        slot = (int)((state >> 24) & 7);
        unsigned int saved = FM_arena_lock_acquire(&shared_lock);
        if (held[slot]) {
            if (held[slot][0] != (unsigned char)slot + 1 || FM_arena_release(&shared, held[slot]) != 0)
                thread_failed = 1;
            held[slot] = NULL;
        } else {
            held[slot] = FM_arena_allocate(&shared, 100 + ((state >> 8) & 2047));
            if (held[slot]) held[slot][0] = (unsigned char)slot + 1;
        }
        FM_arena_lock_release(&shared_lock, saved);
    }
    for (slot = 0; slot < 8; slot++) if (held[slot]) {
        unsigned int saved = FM_arena_lock_acquire(&shared_lock);
        if (FM_arena_release(&shared, held[slot]) != 0) thread_failed = 1;
        FM_arena_lock_release(&shared_lock, saved);
    }
    return NULL;
}

int main(void)
{
    pthread_t threads[4];
    uintptr_t n;
    void *big;
    CHECK(FM_arena_init(&shared, shared_buffer, sizeof shared_buffer) == 0);
    for (n = 0; n < 4; n++) CHECK(pthread_create(&threads[n], NULL, worker, (void *)(n + 1)) == 0);
    for (n = 0; n < 4; n++) pthread_join(threads[n], NULL);
    CHECK(!thread_failed);
    CHECK(shared_lock.word == 0);
    big = FM_arena_allocate(&shared, sizeof shared_buffer - 16);
    CHECK(big == shared_buffer + 16);
    puts("ok");
    return 0;
}
