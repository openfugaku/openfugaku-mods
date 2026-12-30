#ifndef FM_X70_SHOOTING_HEADING_H
#define FM_X70_SHOOTING_HEADING_H

/* overlay_draw_special_selection (stock 0x01a0968c), event 1 / setting
 * 0x166: the exposure-mode caption replaces the ordinary SCENE POSITION row. */
static inline unsigned int FM_X70_shootingHeadingResource(unsigned int mode, unsigned int menu_variant)
{
    if (menu_variant - 4u < 3u) return 0xde0;
    switch (mode) {
    case 0: return 0x12d;
    case 1: return 0x125;
    case 5: return 0x12e;
    case 8: return 0x12f;
    case 11: return 0x130;
    case 14: case 15: return 0xde0;
    case 29: return 0x12b;
    case 31: return 0xf4;
    case 32: return 0x131;
    case 33: case 37: return 0x128;
    case 34: return 0x129;
    case 35: return 0x12a;
    case 36: return 0x127;
    case 44: return 0x126;
    default: return 0;
    }
}

#endif
