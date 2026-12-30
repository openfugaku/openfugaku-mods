#include "x70_menu.h"
#include <stdint.h>
#include "xpp_menu_context.h"

extern volatile unsigned char ui_mode, menu_open;
extern char menu_node[], ui_screen_request[];
extern void ui_screen_request_send(void *request);
extern int osd_display_route(uint8_t route[10]);
extern void *osd_display_handle(unsigned index);
extern void osd_queue_present(void (*complete)(void), void *display);
extern const char setup_connect_table[];

int xpp_menu_playing(void) { return ui_mode == MODE_PLAY && !menu_open; }
int xpp_menu_playback_mode(void) { return ui_mode == MODE_PLAY || ui_mode == MODE_SETUP_PLAY; }
int xpp_menu_playback_pending(void) { return xpp_menu_playback_mode() && !menu_open; }

unsigned int xpp_menu_stick_button(unsigned int *code)
{
    unsigned int raw = *code;
    if (raw < XPP_MENU_STICK_UP || raw > XPP_MENU_STICK_PUSH) return 0;
    switch (raw) {
    case XPP_MENU_STICK_PUSH:  *code = 1; break;
    case XPP_MENU_STICK_UP:    *code = 2; break;
    case XPP_MENU_STICK_DOWN:  *code = 3; break;
    case XPP_MENU_STICK_LEFT:  *code = 4; break;
    case XPP_MENU_STICK_RIGHT: *code = 5; break;
    }
    return 1u << (16 + raw - XPP_MENU_STICK_UP);
}

int xpp_menu_connection_open(void)
{
    return xpp_menu_context_open(ui_mode, menu_open) &&
           *(const volatile uint32_t *)menu_node == (uint32_t)(uintptr_t)setup_connect_table;
}

int xpp_menu_playback_position(struct xpp_menu_position *out)
{
    if (!xpp_menu_playback_mode() || menu_open != 1) return 0;
    const volatile uint32_t *node = (const volatile uint32_t *)menu_node;
    out->table = node[0];
    out->row = node[2];
    return 1;
}

/* UI task only. LAST_SCR can leave an unchanged playback scene on screen.
 * Request a fresh pixmap for the active display, not a mode switch. */
void xpp_menu_redraw_overlay(void)
{
    if (xpp_menu_playing()) {
        uint8_t route[10];
        if (osd_display_route(route) || (!route[2] && route[4] == 1)) return;
        void *display = osd_display_handle(route[3] ? 1 : 0);
        if (display) osd_queue_present(0, display);
    } else if (menu_open == 1) {
        ui_screen_request_send(ui_screen_request);
    }
}
