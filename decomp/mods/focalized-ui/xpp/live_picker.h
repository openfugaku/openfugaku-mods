#ifndef XPP_FOCAL_LIVE_PICKER_H
#define XPP_FOCAL_LIVE_PICKER_H

#include "fm_menu.h"

/* FILM SIMULATION and WHITE BALANCE on the shared menu tree's live picker
 * (MenuLivePicker, xt20_image_quality.c). The shared picker names its texts
 * as resources; these are the ones no stock row names, and the key control
 * each inline footer hint draws (the X70 embeds a key glyph in its caption,
 * the X-T20 draws stock's own key artwork or word). */
enum {
    XPP_FOCAL_LIVE_KEY_LEFT = 1,   /* stock's LEFT control: the caret */
    XPP_FOCAL_LIVE_KEY_CONFIRM,    /* the MENU/OK key, labelled "OK" */
    XPP_FOCAL_LIVE_KEY_DISP,       /* the DISP/BACK key, labelled "DISP" */
};
/* The LUT level's INFO/EDIT hint: no stock row names it. */
#define XPP_FOCAL_LIVE_HINT_LUT_INFO 0x80000015u
/* Walk the native selector to the stock editor for the focused option. */
int FM_XppFocal_liveHandOff(unsigned int index);

struct Focalized_MenuLivePickerBody;
const struct Focalized_MenuLivePickerBody *FM_XppFocal_aspectPicker(FM_MenuId row);
/* The wheel for a row whose effect the live image shows now, or 0. */
const struct Focalized_MenuLivePickerBody *FM_XppFocal_effectPicker(FM_MenuId row);
void FM_XppFocal_liveSurround(uint32_t key);

#endif
