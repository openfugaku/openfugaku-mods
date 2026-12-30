/* Host stand-in for lib/lifetime: only the allocator the host run needs. */
#ifndef X70_LIFETIME_H
#define X70_LIFETIME_H

void *x70_malloc(unsigned int bytes);
void x70_free(void *block);

#endif
