/* Modes with a baseline are drive modes of lib/bindings, so a BKT position and
 * a remapped DRIVE DIAL position enter and leave them alike. */
#include "fujimod_drive_modes.h"
#include "dial.h"

int bkt_dial_register(const char *name, const char *caption, const char *baseline,
                      void (*enter)(void), void (*leave)(void))
{
    return bindings_drive_mode_register_on(name, caption, baseline, enter, leave);
}

int bkt_dial_carry(unsigned int bank, const char *name)
{
    return bindings_drive_value_carry(bank ? "BKT2" : "BKT1", name);
}

int bkt_dial_active(const char *name)
{
    return bindings_drive_mode_active(name);
}
