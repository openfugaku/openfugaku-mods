#include <assert.h>
#include <stddef.h>
#include "../../xpp/backup.h"
#include "block.h"

static _Alignas(64) unsigned char heap[FM_BACKUP_BLOCK_BYTES + 64];
static int held, refused;

char *block_address(void) { return (char *)heap + 64; }
void block_refuse(int refuse) { refused = refuse; }
int block_held(void) { return held; }

void *x70_malloc(unsigned int bytes)
{
    assert(bytes == FM_BACKUP_BLOCK_BYTES + 63 && !held);
    if (refused) return NULL;
    held = 1;
    block_taken();
    return heap + 1;
}

void x70_free(void *block)
{
    assert(held && block == heap + 1);
    held = 0;
    block_released();
}
