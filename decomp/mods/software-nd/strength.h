#ifndef SOFTWARE_ND_STRENGTH_H
#define SOFTWARE_ND_STRENGTH_H
#include "planner.h"

/* The choices, in the order every presentation shows them. Choice n is strength
 * n - 1 (planner.h); choice 0 is OFF. */
#define SOFTWARE_ND_CHOICES 6
/* Labels and saved names in that order; without OFF where another drive is OFF. */
extern const char *const software_nd_choice_labels[];
extern const char *const software_nd_choice_names[];

/* The choice, kept by control.c, or by drive_mode.c where SOFTWARE ND is a drive
 * mode of its own. */
unsigned int software_nd_choice(void);
int software_nd_choose(unsigned int choice);
unsigned int software_nd_saved_strength(void);
/* The photographer chose something since the camera started. */
int software_nd_touched(void);
/* The saved strength and selection. 0, or a negative error. */
int software_nd_load(unsigned int strength, int selected);
#endif
