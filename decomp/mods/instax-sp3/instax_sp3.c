/* instax PRINTER PRINT gives an instax SHARE SP-3 its own square picture. */
#include "fm_event.h"
#include "fm_instax_print.h"

static void print_square(const struct FM_InstaxPrintToSp3 *print)
{
    *print->square = 1;
}
FM_ON(FM_InstaxPrintToSp3, print_square);
