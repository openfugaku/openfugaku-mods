/* The FUJIMOD page as a declared node. XP5 builds the stock page itself
 * (lib/fujimod-page); this declaration, linked only with the projection, gives
 * mods a node to attach rows to. */
#include "fm_menu_declare.h"

FM_MENU(fujimod_page, PAGE("FUJIMOD"));
FM_MENU_ATTACH(fujimod_page, IN(shooting));
