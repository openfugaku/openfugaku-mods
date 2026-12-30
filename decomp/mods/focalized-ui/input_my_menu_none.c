#include "input_profile.h"

/* A body whose X100VI look has no MY MENU: no key pins or removes a row. */
unsigned int Focalized_inputMyMenuKey(unsigned int key, unsigned int phase)
{
    (void)key; (void)phase;
    return 0;
}
