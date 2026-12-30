#ifndef FM_XPP_STILL_ARENA_H
#define FM_XPP_STILL_ARENA_H

/* A single still run owns a 64-byte-aligned CPU scratch block. The checked
 * target graph selects its allocator and paired release. No device uses it. */
unsigned char *FM_XppStillArena_reserve(unsigned int bytes, unsigned int converting_raw);
void FM_XppStillArena_release(unsigned char *arena, unsigned int converting_raw);

/* The memory a run would take with every pass whose current settings want it. */
unsigned int FM_XppStill_workspaceBytes(void);

/* The REC block for a holder that is not a still run, such as a scanner. A photo needs it more: its
 * reserve() recalls the block and waits for it, up to a second. The holder polls recalled() and then
 * releases the block (converting_raw 0) as soon as it can. 0 while a run owns or waits for the block. */
unsigned char *FM_XppStillArena_lend(unsigned int bytes);
int FM_XppStillArena_recalled(void);

#endif
