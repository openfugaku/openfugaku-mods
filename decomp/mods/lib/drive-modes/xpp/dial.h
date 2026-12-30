#ifndef FM_BKT_MODES_DIAL_H
#define FM_BKT_MODES_DIAL_H

/* The drive dial under BKT SELECT: dial_bindings.c where lib/bindings remaps
 * the dial, dial_none.c where stock alone reads it. */
int bkt_dial_register(const char *name, const char *caption, const char *baseline,
                      void (*enter)(void), void (*leave)(void));
/* BKT1 (0) or BKT2 (1) carries the mode `name`, or stock's bracket for 0. */
int bkt_dial_carry(unsigned int bank, const char *name);
int bkt_dial_active(const char *name);
/* The live-view icon of the mode in use (struct FM_BktMode mark), or 0. */
unsigned int bkt_mode_mark(void);

#endif
