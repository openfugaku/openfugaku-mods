/* The declarations this check names rows of: an interface page shaped like
 * MY MENU (a command, a computed list and a group) that must never pin
 * itself, beside an interface tree the build does name (a mountable page). */
#include "fm_action_declare.h"
#include "fm_menu_declare.h"

FM_ACTION(identity_pin, .name = "identity.pin", .label = "PIN", .run = Identity_pin);
void Identity_pin(uint32_t item);
FM_ACTION(identity_open, .name = "identity.open", .label = "OPEN", .run = Identity_open);
void Identity_open(uint32_t item);
FM_MENU(my_menu, PAGE("MY MENU",
    COMMAND(identity_pin, TEXT(Identity_pinText)),
    ROWS(Identity_rowCount, Identity_rowNode),
    GROUP(customize, "CUSTOMIZE", COMMAND(identity_open))), INTERFACE);
FM_MENU(mount, PAGE("MOUNT", INFO(focal, "FOCAL", Identity_focalText)), INTERFACE);
