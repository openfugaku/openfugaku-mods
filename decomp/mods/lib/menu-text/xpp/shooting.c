/* Titles, key hints and centered lines of the shooting display. */
#include "../include/x70_text.h"
#include "fm_shooting_text.h"

int x70_text_guidance_title(const char *label)
{
    FM_ShootingText_line(FM_SHOOTING_TEXT_TITLE, label);
    return 0;
}

/* The shooting display has no key-hint cells here: a title names its key. */
int x70_text_guidance(enum x70_text_guidance_key key, const char *label)
{
    (void)key;
    (void)label;
    return 0;
}

/* Centered on the display, white on the plate, whatever the caller's palette. */
int x70_text_draw(int x, int y, const char *ascii, int fg, int bg, int bg_alpha, enum x70_text_align align)
{
    (void)x; (void)fg; (void)bg; (void)bg_alpha;
    if (align != X70_TEXT_CENTER) return -1;
    FM_ShootingText_line(y, ascii);
    return 0;
}
