#ifndef D_RANGE_PRIORITY_H
#define D_RANGE_PRIORITY_H
#include "fm_tone_range.h"
enum { PRIORITY_OFF, PRIORITY_AUTO, PRIORITY_WEAK, PRIORITY_STRONG, PRIORITY_COUNT };
/* saved: the keys OFF returns to, by enum FM_ToneRange. */
struct priority_state { int mode, saved[FM_TONE_RANGE_COUNT]; };
struct priority_stock {
    int (*read)(unsigned int setting);
    void (*apply)(unsigned int setting, int key);
    int (*available)(unsigned int setting, int key);
    int soft_tone;
};
int priority_allowed(const struct priority_stock *, int mode);
int priority_select(struct priority_state *, const struct priority_stock *, int mode);
void priority_enforce(const struct priority_state *, const struct priority_stock *);
#endif
