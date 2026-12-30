#ifndef MATTE_MOD_H
#define MATTE_MOD_H

#include "fm_picture_canvas.h"
#include "matte.h"
#include "stored.h"

struct MattePolicy {
    unsigned int enabled;
    unsigned int color;
    unsigned int border;
    unsigned int shrink;
    struct matte_ratio ratio;
};

extern volatile int Matte_enabled;
extern volatile int Matte_colorSetting;
extern volatile int Matte_borderSetting;
extern volatile int Matte_shrinkSetting;
extern volatile unsigned short Matte_ratioWidth, Matte_ratioHeight;
#if FM_PICTURE_CANVAS_SCALES
/* enum MatteStoredRatio. Elsewhere the two numbers say it: 0 : 0 is the equal border. */
extern volatile int Matte_ratioKind;
#endif
extern struct x70_settings_file Matte_settings;

/* 1 when `border` with this SHRINK TO FIT makes a canvas for the shot the settings take now: the capture's own rule. */
int Matte_borderComposes(unsigned int border, unsigned int shrink);
struct matte_size Matte_borderSize(unsigned int border);

#endif
