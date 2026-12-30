/* No remappable drive dial: a mode with a baseline is refused, and a mode that
 * runs as a stock bracket needs no dial. */
#include "dial.h"

int bkt_dial_register(const char *name, const char *caption, const char *baseline,
                      void (*enter)(void), void (*leave)(void))
{
    (void)name;
    (void)caption;
    (void)baseline;
    (void)enter;
    (void)leave;
    return -95;  /* ENOTSUP */
}

int bkt_dial_carry(unsigned int bank, const char *name)
{
    (void)bank;
    return name ? -95 : 0;
}

int bkt_dial_active(const char *name)
{
    (void)name;
    return 0;
}
