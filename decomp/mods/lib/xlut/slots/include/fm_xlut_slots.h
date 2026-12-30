#ifndef FM_XLUT_SLOTS_H
#define FM_XLUT_SLOTS_H

#include <stdbool.h>

struct FM_Xlut;

/* A single consumer chooses OFF (0) or LUT 1 through 7. Storage and
 * validation run outside capture. A missing or invalid file stays off
 * until another selection. A successful acquire requires one release. */
void FM_Xlut_select(unsigned int slot);
bool FM_Xlut_available(unsigned int slot);
const struct FM_Xlut *FM_Xlut_acquire(unsigned int slot);
void FM_Xlut_release(unsigned int slot);

#endif
