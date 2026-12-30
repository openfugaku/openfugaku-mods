#ifndef FM_FIXED_MEMORY_H
#define FM_FIXED_MEMORY_H

struct FM_FixedArena {
    unsigned int physical, bytes;
    unsigned int faults;   /* overlapping slots taken that the build did not plan */
};

/* The image's permanent arena, claimed before stock's first resource-set
 * selection and never released. Cached at physical, uncached at
 * physical | 0x40000000. Contents are undefined until the owner initializes
 * them. */
const struct FM_FixedArena *FM_fixedArena(void);

/* Single borrower. Stock owns the window except during an explicit
 * record-memory reservation. On group reset protect the whole window until
 * the next reset so an outstanding DMA can finish. Discard old descriptors
 * when generation changes, even on reselection of the same resource set. */
struct FM_LoanWindow {
    unsigned int start, end;
    volatile unsigned int active, generation;
};
extern struct FM_LoanWindow FM_fixedLoan;

#endif
