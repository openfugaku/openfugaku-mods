/* Borrowed buffers from the stock netstack heap.  The Wi-Fi stack and Mbed
 * TLS allocate from the same best-fit heap, so a borrower takes one block and
 * returns it before the next exchange. */
#include <stddef.h>
#include <string.h>

#include "fm_net_platform.h"

extern void *netx_allocate_heap_bytes(unsigned int bytes);
extern void netx_free_heap_bytes(void *payload);

void *fm_net_platform_allocate(unsigned int bytes)
{
    void *memory;

    if (bytes == 0)
        return 0;
    memory = netx_allocate_heap_bytes(bytes);
    if (memory != 0)
        memset(memory, 0, bytes);
    return memory;
}

void fm_net_platform_release(void *memory)
{
    if (memory != 0)
        netx_free_heap_bytes(memory);
}
