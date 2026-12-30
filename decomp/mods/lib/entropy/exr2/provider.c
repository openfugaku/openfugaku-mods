#include "api.h"
#include "../include/fm_entropy.h"

int random_get_bytes(void *buffer, size_t length);

int FM_Entropy_fill(void *buffer, size_t length)
{
    return random_get_bytes(buffer, length) == 0;
}
