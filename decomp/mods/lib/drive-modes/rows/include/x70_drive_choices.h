#ifndef X70_DRIVE_CHOICES_H
#define X70_DRIVE_CHOICES_H
#include "x70_drive_modes.h"
/* The choices mods add to the DRIVE action (Fn and Quick Menu), after stock's.
 * `modes` holds the registered modes in any order. A plain mode is left out:
 * only the DRIVE screen can turn it on. So is one with its own action. */
struct x70_drive_choice {
    const struct x70_drive_mode *mode;
    unsigned int row;   /* the mode's place in `modes` */
    unsigned int index; /* the choice's place in the mode */
};
int x70_drive_mode_offered(const struct x70_drive_mode *mode);
unsigned int x70_drive_choice_count(const struct x70_drive_mode *const *modes, unsigned int rows);
/* The choice at `index` of the added ones; 0 past the last. */
int x70_drive_choice_at(const struct x70_drive_mode *const *modes, unsigned int rows, unsigned int index,
                        struct x70_drive_choice *out);
/* The choice an action key names; 0 for a stock key or a mode that is not offered. */
int x70_drive_choice_for_key(const struct x70_drive_mode *const *modes, unsigned int rows, unsigned int key,
                             struct x70_drive_choice *out);
unsigned int x70_drive_choice_key(const struct x70_drive_choice *choice);
#endif
