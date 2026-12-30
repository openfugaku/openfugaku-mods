/* What the pages of a camera that adds a canvas (menu.c) and of one that scales the photograph (scaled_menu.c) share. */
#ifndef MATTE_MENU_H
#define MATTE_MENU_H

#include "fm_action_declare.h"
#include "stored.h"

static const struct FM_ActionChoiceDeclaration colors[] = {
    {"WHITE", MATTE_COLOR_WHITE}, {"BLACK", MATTE_COLOR_BLACK}, {"50% GRAY", MATTE_COLOR_GRAY_50}
};

static inline void copyText(char *out, unsigned int size, const char *text)
{
    unsigned int index = 0;
    while (text[index] && index + 1 < size) {
        out[index] = text[index];
        ++index;
    }
    out[index] = 0;
}

#endif
