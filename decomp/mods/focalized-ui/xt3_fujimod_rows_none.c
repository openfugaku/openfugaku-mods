/* No STOCK-look rows below MENU STYLE: the body shows the mods' rows in the X100VI look's FUJIMOD
 * SET-UP (xt3_fujimod_setup.c). Bodies without that look take xt3_fujimod_rows.c. */
#include "xt3_fujimod_rows.h"

unsigned int Focalized_xt3SetupCount(unsigned int list)
{
    (void)list;
    return 0;
}

const char *Focalized_xt3SetupLabel(unsigned int list, unsigned int index)
{
    (void)list;
    (void)index;
    return "";
}

const char *Focalized_xt3SetupValue(unsigned int list, unsigned int index)
{
    (void)list;
    (void)index;
    return "";
}

int Focalized_xt3SetupOpensList(unsigned int list, unsigned int index)
{
    (void)list;
    (void)index;
    return 0;
}

unsigned int Focalized_xt3SetupCurrent(unsigned int list, unsigned int index)
{
    (void)list;
    (void)index;
    return 0;
}

const char *Focalized_xt3SetupChoice(unsigned int list, unsigned int index, unsigned int key)
{
    (void)list;
    (void)index;
    (void)key;
    return "";
}

int Focalized_xt3SetupApply(unsigned int list, unsigned int index, unsigned int key)
{
    (void)list;
    (void)index;
    (void)key;
    return 0;
}

const char *Focalized_xt3SetupBusyText(unsigned int key, unsigned int line)
{
    (void)key;
    (void)line;
    return "";
}

int Focalized_xt3SetupBusy(void) { return 0; }
unsigned int Focalized_xt3SetupBusyPhase(void) { return 0; }
void Focalized_xt3SetupBusyShown(unsigned int phase) { (void)phase; }
