#ifndef FM_FOCAL_HELD_KEYS_H
#define FM_FOCAL_HELD_KEYS_H

/* Presses the root took whose release has not arrived, for codes the runtime's
 * 1024-bit map does not cover: the X-Processor Pro's notification codes
 * (AE-L 0x2023, AF-L 0x2024, the rear dial's push 0x201f, Delete 0x203c) and
 * the drive dial's 0x50xx. Only a handful can ever be down at once, so the
 * table is sparse: a short array scanned by code, no allocation, and no
 * bitmap covering the whole notification range. */
#define FM_FOCAL_HELD_KEY_SLOTS 8u

struct FM_FocalHeldKey {
    unsigned int code;
    int held;
};

struct FM_FocalHeldKeys {
    struct FM_FocalHeldKey entry[FM_FOCAL_HELD_KEY_SLOTS];
};

/* 1 while a press of `code` is recorded. */
int FM_FocalHeldKeys_test(const volatile struct FM_FocalHeldKeys *keys,
                               unsigned int code);
/* Record a press. 1 when recorded (or already held), 0 when the table is
 * full: the runtime then leaves the press and its release to stock. */
int FM_FocalHeldKeys_set(volatile struct FM_FocalHeldKeys *keys,
                              unsigned int code);
/* Release a press. */
void FM_FocalHeldKeys_clear(volatile struct FM_FocalHeldKeys *keys,
                                 unsigned int code);
/* 1 while any press is recorded. */
int FM_FocalHeldKeys_any(const volatile struct FM_FocalHeldKeys *keys);

#endif
