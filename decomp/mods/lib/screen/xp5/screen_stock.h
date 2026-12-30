#ifndef FM_SCREEN_XP5_STOCK_H
#define FM_SCREEN_XP5_STOCK_H
#include <stdint.h>
#include "api.h"

/* Shared declarations for the four stock imports qualified by locate.py. */
extern const volatile uint32_t osd_ui_mode, osd_menu_active;
extern int osd_convert_install(int row, int arg);
extern int osd_install_plane(int index, const void *size, void *rows,
                             uint16_t *lengths, int zero, int present);
#endif
