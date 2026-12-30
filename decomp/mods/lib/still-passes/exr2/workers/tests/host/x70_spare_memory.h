/* A plan record is a 32-bit linker section; no stage here borrows spare memory (the arena has a slice for each). */
#ifndef X70_SPARE_MEMORY_H
#define X70_SPARE_MEMORY_H
#define FM_MEMORY_PLAN(name, ...) _Static_assert(1, #name)
#define FM_PLAN_RESERVE(name, bytes) x70_spare_memory_reserve((unsigned int)(bytes), 32)
void *x70_spare_memory_reserve(unsigned int bytes, unsigned int alignment);
void x70_spare_memory_release(void *storage);
#endif
