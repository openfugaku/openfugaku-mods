#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "fm_arena.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static unsigned char buffer[64 * 1024] __attribute__((aligned(16)));

int main(void)
{
    struct fm_arena a;
    void *x, *y, *z, *big;
    int i;

    CHECK(FM_arena_init(&a, buffer + 1, sizeof buffer - 16) == -1);
    CHECK(FM_arena_init(&a, buffer, 16) == -1);
    CHECK(FM_arena_init(&a, buffer, sizeof buffer) == 0);
    CHECK(FM_arena_allocate(&a, 0) == NULL);

    /* alignment */
    x = FM_arena_allocate(&a, 1);
    y = FM_arena_allocate(&a, 5000);
    z = FM_arena_allocate(&a, 17);
    CHECK(x && y && z);
    CHECK(((uintptr_t)x & 15) == 0 && ((uintptr_t)y & 15) == 0 && ((uintptr_t)z & 15) == 0);
    CHECK(x != y && y != z && FM_arena_contains(&a, x));
    CHECK(!FM_arena_contains(&a, &a));

    /* coalescing: free outer blocks, then the middle; the whole arena is one block again */
    CHECK(FM_arena_release(&a, x) == 0);
    CHECK(FM_arena_release(&a, z) == 0);
    CHECK(FM_arena_release(&a, y) == 0);
    big = FM_arena_allocate(&a, sizeof buffer - 16);
    CHECK(big == buffer + 16);
    CHECK(FM_arena_allocate(&a, 1) == NULL);       /* exhausted */
    CHECK(FM_arena_release(&a, big) == 0);

    /* an external wipe of the buffer invalidates the arena until it is formatted again */
    CHECK(FM_arena_valid(&a));
    for (i = 0; i < (int)sizeof buffer; i++) buffer[i] = 0xff;
    CHECK(!FM_arena_valid(&a));
    CHECK(FM_arena_allocate(&a, 5000) == NULL);
    CHECK(FM_arena_init(&a, buffer, sizeof buffer) == 0);
    CHECK(FM_arena_valid(&a));
    big = FM_arena_allocate(&a, sizeof buffer - 16);
    CHECK(big == buffer + 16);
    CHECK(FM_arena_release(&a, big) == 0);

    /* bad frees */
    CHECK(FM_arena_release(&a, big) == -1);        /* double free */
    CHECK(FM_arena_release(&a, buffer + 3) == -1);
    CHECK(FM_arena_release(&a, &a) == -1);

    /* reuse of a freed hole, first fit */
    x = FM_arena_allocate(&a, 1000);
    y = FM_arena_allocate(&a, 1000);
    z = FM_arena_allocate(&a, 1000);
    CHECK(FM_arena_release(&a, x) == 0);
    CHECK(FM_arena_allocate(&a, 1000) == x);
    CHECK(FM_arena_release(&a, y) == 0);
    CHECK(FM_arena_release(&a, x) == 0);           /* x+y merge */
    CHECK(FM_arena_allocate(&a, 2000) == x);
    CHECK(FM_arena_release(&a, x) == 0);
    CHECK(FM_arena_release(&a, z) == 0);

    /* exhaustion by many blocks, then full recovery */
    {
        void *blocks[1024];
        int n = 0;
        while (n < 1024 && (blocks[n] = FM_arena_allocate(&a, 1000)) != NULL)
            n++;
        CHECK(n > 50 && n < 1024);
        for (i = 0; i < n; i += 2) CHECK(FM_arena_release(&a, blocks[i]) == 0);
        for (i = 1; i < n; i += 2) CHECK(FM_arena_release(&a, blocks[i]) == 0);
        big = FM_arena_allocate(&a, sizeof buffer - 16);
        CHECK(big == buffer + 16);
        CHECK(FM_arena_release(&a, big) == 0);
    }

    puts("ok");
    return 0;
}
