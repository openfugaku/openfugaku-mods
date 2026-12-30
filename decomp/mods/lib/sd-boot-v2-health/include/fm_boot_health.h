/* Boot health of an SD boot v2 release: counts the sessions in a row that
 * ended without the runtime closing them, so a confirmed release that keeps
 * crashing before it confirms at REC is abandoned like an unconfirmed one.
 * The runtime closes a session once it confirms the release at REC. */
#ifndef FM_BOOT_HEALTH_H
#define FM_BOOT_HEALTH_H

/* Unclean sessions in a row after which a confirmed release is abandoned. */
#define FM_BOOT_HEALTH_UNCLEAN_LIMIT 3

/* present is 0 for a missing or torn record, which counts nothing. */
struct FM_BootHealth {
    int present;
    int slot;      /* 0 for A.JSN, 1 for B.JSN */
    int gen;
    int open;      /* a session was started and not closed */
    int unclean;   /* earlier sessions in a row that were never closed */
};

enum FM_BootHealthVerdict {
    FM_BOOT_HEALTH_BOOT = 0,     /* write next and boot the release */
    FM_BOOT_HEALTH_ABANDON = 1   /* abandon the confirmed release */
};

/* A boot of release (slot, gen) starts a session. A previous record of the
 * same release that is still open adds one unclean session; anything else
 * starts from zero. A confirmed release whose unclean sessions reach the
 * limit is abandoned, and next is then the closed record that lets a retry
 * of that release start from zero. An unconfirmed release always boots: its
 * attempt count in STATE.JSN already limits it. */
enum FM_BootHealthVerdict FM_BootHealth_begin(const struct FM_BootHealth *previous,
                                              int slot, int gen, int confirmed,
                                              struct FM_BootHealth *next);

/* The record that ends release (slot, gen)'s session cleanly. */
void FM_BootHealth_closed(int slot, int gen, struct FM_BootHealth *next);

#endif
