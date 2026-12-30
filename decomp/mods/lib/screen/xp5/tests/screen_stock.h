#ifndef FM_TEST_SCREEN_API_H
#define FM_TEST_SCREEN_API_H
#include <stdint.h>
#include "fm_event_host.h"

static uint32_t osd_ui_mode, osd_menu_active;
static int osd_install_plane(int, const void *, void *, uint16_t *, int, int);
#endif
