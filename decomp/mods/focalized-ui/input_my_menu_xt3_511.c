#include "input_profile.h"
#include "x70_menu.h"

/* AE-LOCK and AF-LOCK (control-ids.generated.json events 8226 and 8227): MY MENU's pin buttons;
 * DELETE (8251) removes a MY MENU item. */
enum {
    XT3_KEY_AE_LOCK = 0x2022,
    XT3_KEY_AF_LOCK = 0x2023,
    XT3_KEY_DELETE = 0x203b,
};

unsigned int Focalized_inputMyMenuKey(unsigned int key, unsigned int phase)
{
    if (phase != X70_MENU_KEY_PRESS) return 0;
    switch (key) {
    case XT3_KEY_AE_LOCK: return FOCALIZED_KEY_AE_LOCK;
    case XT3_KEY_AF_LOCK: return FOCALIZED_KEY_AF_LOCK;
    case XT3_KEY_DELETE: return FOCALIZED_KEY_DELETE;
    default: return 0;
    }
}
