#include <stdbool.h>
#include <stddef.h>

#include "upstream/tlsf/include/tlsf.h"

__attribute__((weak)) void block_absorb_post_hook(void *start, size_t size, bool is_free)
{
    (void)start;
    (void)size;
    (void)is_free;
}

__attribute__((weak)) bool tlsf_check_hook(void *start, size_t size, bool is_free)
{
    (void)start;
    (void)size;
    (void)is_free;
    return true;
}
